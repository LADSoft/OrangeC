/* Software License Agreement
 *
 *     Copyright(C) 1994-2026 David Lindauer, (LADSoft)
 *
 *     This file is part of the Orange C Compiler package.
 *
 *     The Orange C Compiler package is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 *
 *     The Orange C Compiler package is distributed in the hope that it will be useful,
 *     but WITHOUT ANY WARRANTY; without even the implied warranty of
 *     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *     GNU General Public License for more details.
 *
 *     You should have received a copy of the GNU General Public License
 *     along with Orange C.  If not, see <http://www.gnu.org/licenses/>.
 *
 *     contact information:
 *         email: TouchStone222@runbox.com <David Lindauer>
 *
 *
 */

#include <cstdio>
#include <malloc.h>
#include <cstring>
#include <climits>
#include "ioptimizer.h"
#include "beinterfdefs.h"
#include <cstdarg>
#include <map>
#include "config.h"
#include "ildata.h"
#include "memory.h"
#include "iblock.h"
#include "OptUtils.h"
#include "Utils.h"
#include <unordered_set>
#include <algorithm>
#include "iflowgraph.h"
#include "igen.h"
#include "itemp.h"
namespace Optimizer
{
std::map<IMODE*, IMODE*> loadHash;
std::unordered_map<CASTTEMP*, IMODE*, OrangeC::Utils::fnv1a32_binary<sizeof(CASTTEMP)>, OrangeC::Utils::bin_eql<sizeof(CASTTEMP)>>
    castHash;
static unsigned long long shifts[sizeof(long long) * 8];

void constoptinit(void)
{
    int i;
    for (i = 0; i < sizeof(long long) * 8; i++)
        shifts[i] = ((unsigned long long)1) << i;
}

/*-------------------------------------------------------------------------*/

IMODE* make_fimmed(int size, FPF f)
/*
 *      make a node to reference an immediate value i.
 */

{
    IMODE* ap = Allocate<IMODE>();
    ap->mode = i_immed;
    ap->offset = Allocate<SimpleExpression>();
    ap->offset->type = se_f;
    ap->offset->f = f;
    ap->offset->sizeFromType = size;
    ap->size = size;
    return ap;
}

/*-------------------------------------------------------------------------*/

IMODE* make_parmadj(long i)
/*
 *			make a direct immediate, e.g. for parmadj
 */
{
    IMODE* ap = Allocate<IMODE>();
    ap->mode = i_immed;
    ap->offset = Allocate<SimpleExpression>();
    ap->offset->type = se_i;
    ap->offset->i = i;
    return ap;
}

IMODE* GetLoadTemp(IMODE* dest)
{
    auto it = loadHash.find(dest);
    if (it != loadHash.end())
        return it->second;
    return nullptr;
}
IMODE* LookupStoreTemp(IMODE* dest, IMODE* src) { return src; }
IMODE* LookupLoadTemp(IMODE* dest, IMODE* source)
{
    (void)dest;

    if (chosenAssembler->arch->denyopts & DO_UNIQUEIND)
    {
        return tempreg(source->size, 0);
    }
    if ((source->mode != i_immed) && (source->offset->type != se_tempref || source->mode == i_ind))
    {
        if (source->bits || (source->size >= ISZ_FLOAT && !chosenAssembler->arch->hasFloatRegs))
        {
            source = tempreg(source->size, false);
        }
        else
        {
            IMODE* found = GetLoadTemp(source);
            if (!found)
            {
                found = tempreg(source->size, false);
                found->offset->sp->loadTemp = true;
                found->vol = source->vol;
                found->restricted = source->restricted;
                loadHash[source] = found;
            }
            return found;
        }
    }
    return source;
}
IMODE* LookupImmedTemp(IMODE* dest, IMODE* source) { return source; }
IMODE* LookupCastTemp(IMODE* im, int size)
{
    if (im->mode != i_immed)
    {
        CASTTEMP ch;
        int hash;
        ch.im = im;
        ch.size = size;
        auto it = castHash.find(&ch);
        if (it != castHash.end())
            return it->second;
        auto ch1 = Allocate<CASTTEMP>();
        *ch1 = ch;
        return castHash[ch1] = tempreg(size, 0);
    }
    else
    {
        return tempreg(size, 0);
    }
}
SimpleExpression* simpleExpressionNode(enum se_type type, SimpleExpression* left, SimpleExpression* right)
{
    SimpleExpression* rv = Allocate<SimpleExpression>();
    rv->type = type;
    rv->left = left;
    rv->right = right;
    return rv;
}
SimpleExpression* simpleIntNode(enum se_type type, unsigned long long i)
{
    SimpleExpression* rv = Allocate<SimpleExpression>();
    rv->type = type;
    rv->i = i;
    return rv;
}
IMODE* indnode(IMODE* ap1, int size)
/*
 * copy the address mode and change it to an indirect type
 *
 */
{
    IMODE* ap = nullptr;
    SimpleSymbol* sym;
    if (ap1->mode == i_ind)
    {
        ap = LookupLoadTemp(ap1, ap1);
        if (ap != ap1)
        {
            gen_icode(i_assn, ap, ap1, nullptr);
        }
        ap1 = ap;
    }
    if (ap1->bits)
    {
        IMODE* ap2 = Allocate<IMODE>();
        *ap2 = *ap1;

        if (ap1->mode == i_immed)
        {
            ap2->mode = i_direct;
        }
        else if (ap1->mode == i_direct)
        {
            ap2->mode = i_ind;
        }
        ap2->ptrsize = ap1->size;
        ap2->size = size;
        return ap2;
    }
    if (chosenAssembler->arch->denyopts & DO_UNIQUEIND)
    {
        IMODE* ap2 = tempreg(ap1->size, 0);
        gen_icode(i_assn, ap2, ap1, nullptr);
        ap1 = Allocate<IMODE>();
        *ap1 = *ap2;
        ap1->mode = i_ind;
        ap1->ptrsize = ap1->size;
        ap1->size = size;
        return ap1;
    }
    sym = varsp(ap1->offset);
    if (sym && ap1->mode == i_immed && sym->imvalue && sym->imvalue->size == size)
    {
        ap = sym->imvalue;
        ap->offset = ap1->offset;
    }
    else
    {
        IMODELIST* iml = nullptr;
        if (sym)
        {
            switch (sym->storage_class)
            {
                case scc_auto:
                case scc_parameter:
                case scc_global:
                case scc_localstatic:
                case scc_static:
                case scc_external: {
                    IMODE* im = LookupLoadTemp(ap1, ap1);
                    if (im != ap1)
                        gen_icode(i_assn, im, ap1, nullptr);
                    ap1 = im;
                    sym = im->offset->sp;
                }
                break;
                default:
                    break;
            }
            iml = sym->imind;
            while (iml)
            {
                if (iml->im->size == size)
                {
                    ap = iml->im;
                    break;
                }
                iml = iml->next;
            }
        }
        if (!iml)
        {
            if (sym)
            {
                SimpleExpression* node1 = ap1->offset;
                ap = Allocate<IMODE>();
                *ap = *ap1;
                ap->offset = node1;
                ap->retval = false;
            }
            else
            {
                ap = Allocate<IMODE>();
                *ap = *ap1;
                ap->retval = false;
            }
            ap->ptrsize = ap1->size;
            ap->size = size;
            if (ap1->mode == i_immed)
            {
                ap->mode = i_direct;
                if (sym)
                {
                    if (sym->imvalue && sym->imvalue->size == ap->size)
                        ap = sym->imvalue;
                    else if (sym && !sym->isstructured && sym->sizeFromType == ap->size)
                        sym->imvalue = ap;
                }
            }
            else
            {
                ap->mode = i_ind;
                if (sym)
                {
                    IMODELIST* iml;
                    iml = Allocate<IMODELIST>();
                    iml->next = sym->imind;
                    sym->imind = iml;
                    iml->im = ap;
                }
            }
        }
    }
    return ap;
}
int pwrof2(long long i)
/*
 *      return which power of two i is or -1.
 */
{
    if (chosenAssembler->arch->denyopts & DO_NOMULTOSHIFT)
        return -1;
    if (i > 1)
    {
        int top = sizeof(shifts) / sizeof(long long);
        int bottom = -1;
        while (top - bottom > 1)
        {
            int mid = (top + bottom) / 2;
            if (i < shifts[mid])
            {
                top = mid;
            }
            else
            {
                bottom = mid;
            }
        }
        if (bottom <= 0) /* ignore the oth power*/
            return -1;
        if (i == shifts[bottom])
            return bottom;
    }
    return -1;
}

/*-------------------------------------------------------------------------*/

long long mod_mask(int i)
/*
 *      make a mod mask for a power of two.
 */
{
    if (i >= sizeof(shifts) / sizeof(long long))
        return (long long)-1;
    return shifts[i] - 1;
}

}  // namespace Optimizer
