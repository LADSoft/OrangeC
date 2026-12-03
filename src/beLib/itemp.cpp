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

/* we are only doing local opts on temp variables.  At this point,
 * any variable that does not have its address taken is also made a temp
 * variable
 */
#include <cstdio>
#include <malloc.h>
#include <cstring>
#include "beinterfdefs.h"
#include "iblock.h"
#include "memory.h"
#include "irc.h"
#include "ildata.h"
#include "itemp.h"
#include "my_sprintf.h"
#include "idefines.h"

namespace Optimizer
{
extern ARCH_ASM* chosenAssembler;
std::vector<char> colors;
std::vector<bool> precolored;
int tempCount, tempBottom, nextTemp;
std::vector<TempInfo*> tempInfo;

SimpleExpression* tempenode(void)
{
    Optimizer::SimpleSymbol* sym;
    char buf[256];
    sym = Allocate<Optimizer::SimpleSymbol>();
    sym->storage_class = scc_temp;
    my_sprintf(buf, "$$t%d", tempCount);
    sym->name = sym->outputName = litlate(buf);
    sym->i = tempCount++;
    Optimizer::SimpleExpression* rv = Allocate<Optimizer::SimpleExpression>();
    rv->type = Optimizer::se_tempref;
    rv->sp = sym;
    return rv;
}
IMODE* tempreg(int size, int mode)
/*
 * create a temporary register
 */
{
    Optimizer::IMODE* ap;
    ap = Allocate<Optimizer::IMODE>();
    ap->offset = tempenode();
    ap->offset->sp->tp = Allocate<Optimizer::SimpleType>();
    ap->offset->sp->tp->type = st_i;
    ap->offset->sp->tp->size = sizeFromISZ(size);
    ap->size = size;
    if (mode)
    {
        ap->mode = i_immed;
        ap->offset->sp->imaddress = ap;
    }
    else
    {
        ap->mode = i_direct;
        ap->offset->sp->imvalue = ap;
    }
    return ap;
}
static int AllocatempOpt(int size1)
{
    int t;
    int i;
    IMODE* rv;
    while (nextTemp < tempCount)
    {
        if (!tempInfo[nextTemp]->inUse)
            break;
        nextTemp++;
    }
    if (nextTemp < tempCount)
    {
        int n = tempCount;
        tempCount = nextTemp;
        rv = tempreg(size1, false);
        tempCount = n;
    }
    else
    {
        rv = tempreg(size1, false);
    }
    t = rv->offset->sp->i;
    if (tempCount >= tempInfo.size() - 50)
    {
        tempInfo.resize(tempCount + 2000);
        colors.resize(tempCount + 2000);
        precolored.resize(tempCount + 2000);
        InstructionDefinesSsa.resize(tempCount + 2000);
        BlockDefinesSsa.resize(tempCount + 2000);
        InstructionUsesSsa.resize(tempCount + 2000);
    }
    if (!tempInfo[t])
    {
        tempInfo[t] = oAllocate<TempInfo>();
    }
    else
    {
        memset(tempInfo[t], 0, sizeof(TempInfo));
    }
    tempInfo[t]->enode = rv->offset;
    nextTemp = t;
    tempInfo[t]->partition = t;
    colors[t] = -1;
    tempInfo[t]->inUse = true;
    return t;
}
IMODE* InitTempOpt(int size1, int size2)
{
    int t = AllocatempOpt(size1);
    tempInfo[t]->preSSATemp = -1;
    tempInfo[t]->postSSATemp = -1;
    tempInfo[t]->oldInductionVar = -1;
    if (size2 < 0)
        size2 = -size2;
    if (size2 == ISZ_UINT)
        size2 = chosenAssembler->arch->compatibleIntSize;
    if (size2 == ISZ_ADDR)
    {
        tempInfo[t]->usedAsAddress = true;
        size2 = chosenAssembler->arch->compatibleAddrSize;
    }
    if (size2 >= ISZ_FLOAT && size2 != ISZ_BITINT)
        tempInfo[t]->usedAsFloat = true;
    tempInfo[t]->size = size2;
    return tempInfo[t]->enode->sp->imvalue;
}
void cacheTempSymbol(Optimizer::SimpleSymbol* sym)
{
    if (sym->anonymous && sym->storage_class != scc_parameter)
    {
        if (sym->allocate && !sym->inAllocTable)
        {
            temporarySymbols.push_back(sym);
            sym->inAllocTable = true;
        }
    }
}
void CreateAssemblyTemps()
{
    bool changed = false;
    nextTemp = tempCount;
    QUAD* head = intermed_head;
    while (head)
    {
        if (head->dc.opcode == i_inlineasm)
        {
            head->assemblyTempRegStart = tempCount;
            for (int i = 0; i < head->assemblyRegCount; i++)
            {
                changed = true;
                auto temp = InitTempOpt(ISZ_UINT, 0);
                int n = temp->offset->sp->i;
                tempInfo[n]->inUse = true;
                tempInfo[n]->size = ISZ_UINT;
            }
        }
        head = head->fwd;
    }
    if (changed)
    {
        nextTemp = tempBottom = tempCount;
    }
}

void InitTempInfo(void)
{
    QUAD* head = intermed_head;
    int i;
    nextTemp = tempBottom = tempCount;
    tempInfo.clear();
    tempInfo.resize(tempCount + 2000);
    colors.clear();
    colors.resize(tempCount + 2000);
    precolored.clear();
    precolored.resize(tempCount + 2000);

    for (i = 0; i < tempCount; i++)
    {
        tempInfo[i] = oAllocate<TempInfo>();
        tempInfo[i]->partition = i;
        tempInfo[i]->inUse = true;
    }
    while (head)
    {
        head->temps = 0;
        if (head->dc.opcode != i_block && !head->ignoreMe && head->dc.opcode != i_inlineasm && head->dc.opcode != i_label)
        {
            if (head->ans && (head->ans->mode == i_ind || head->ans->mode == i_direct))
            {
                if (head->ans->offset->type == se_tempref)
                {
                    int tnum = head->ans->offset->sp->i;
                    if (!head->ans->retval)
                        head->temps |= TEMP_ANS;
                    tempInfo[tnum]->enode = head->ans->offset;
                    tempInfo[tnum]->size = head->ans->offset->sp->imvalue->size;
                    if (tempInfo[tnum]->size < 0)
                        tempInfo[tnum]->size = -tempInfo[tnum]->size;
                    if (tempInfo[tnum]->size == ISZ_UINT)
                        tempInfo[tnum]->size = chosenAssembler->arch->compatibleIntSize;
                    if (tempInfo[tnum]->size == ISZ_ADDR)
                    {
                        tempInfo[tnum]->usedAsAddress = true;
                        tempInfo[tnum]->size = chosenAssembler->arch->compatibleAddrSize;
                    }
                    if (tempInfo[tnum]->size >= ISZ_FLOAT && tempInfo[tnum]->size != ISZ_BITINT)
                        tempInfo[tnum]->usedAsFloat = true;
                }
            }
            if (head->dc.left && (head->dc.left->mode == i_ind || head->dc.left->mode == i_direct))
            {
                if (head->dc.left->offset->type == se_tempref)
                {
                    int tnum = head->dc.left->offset->sp->i;
                    if (!head->dc.left->retval)
                        head->temps |= TEMP_LEFT;
                    tempInfo[tnum]->enode = head->dc.left->offset;
                    tempInfo[tnum]->size = head->dc.left->offset->sp->imvalue->size;
                    if (tempInfo[tnum]->size < 0)
                        tempInfo[tnum]->size = -tempInfo[tnum]->size;
                    if (tempInfo[tnum]->size == ISZ_UINT)
                        tempInfo[tnum]->size = chosenAssembler->arch->compatibleIntSize;
                    if (tempInfo[tnum]->size == ISZ_ADDR)
                    {
                        tempInfo[tnum]->usedAsAddress = true;
                        tempInfo[tnum]->size = chosenAssembler->arch->compatibleAddrSize;
                    }
                    if (tempInfo[tnum]->size >= ISZ_FLOAT && tempInfo[tnum]->size != ISZ_BITINT)
                        tempInfo[tnum]->usedAsFloat = true;
                }
            }
            if (head->dc.right && (head->dc.right->mode == i_ind || head->dc.right->mode == i_direct))
            {
                if (head->dc.right->offset->type == se_tempref)
                {
                    int tnum = head->dc.right->offset->sp->i;
                    if (!head->dc.right->retval)
                        head->temps |= TEMP_RIGHT;
                    tempInfo[tnum]->enode = head->dc.right->offset;
                    tempInfo[tnum]->size = head->dc.right->offset->sp->imvalue->size;
                    if (tempInfo[tnum]->size < 0)
                        tempInfo[tnum]->size = -tempInfo[tnum]->size;
                    if (tempInfo[tnum]->size == ISZ_UINT)
                        tempInfo[tnum]->size = chosenAssembler->arch->compatibleIntSize;
                    if (tempInfo[tnum]->size == ISZ_ADDR)
                    {
                        tempInfo[tnum]->usedAsAddress = true;
                        tempInfo[tnum]->size = chosenAssembler->arch->compatibleAddrSize;
                    }
                    if (tempInfo[tnum]->size >= ISZ_FLOAT && tempInfo[tnum]->size != ISZ_BITINT)
                        tempInfo[tnum]->usedAsFloat = true;
                }
            }
        }
        head = head->fwd;
    }
}
}  // namespace Optimizer
