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

/*
 * iblock.c
 *
 * find blocks and do LCSE optimization.  Subroutine calls end blocks;
 * this allows the pointer analysis and GCSE routines to find a wider
 * range of CSEs.  LCSE pass creates lots of dead variables so,
 * we need another optimization to get rid of these later...
 *
 * the DAG handling assumes that Optimizer::IMODE's that describe the same temps have
 * equivalent addresses, e.g. they are the same object.
 *
 */
#include <cstdio>
#include <malloc.h>
#include <cstring>
#include "ioptimizer.h"
#include "beinterfdefs.h"
#include "config.h"
#include "iblock.h"
#include "memory.h"
#include "ilocal.h"
#include "OptUtils.h"
#include "iflowgraph.h"
#include "ilcse.h"
#include "igen.h"

#define DOING_LCSE

namespace Optimizer
{

std::unordered_map<QUAD*, QUAD*, OrangeC::Utils::fnv1a32_binary<DAGCOMPARE>, OrangeC::Utils::bin_eql<DAGCOMPARE>> ins_hash;
std::unordered_map<IMODE**, QUAD*, OrangeC::Utils::fnv1a32_binary<sizeof(IMODE*)>, OrangeC::Utils::bin_eql<sizeof(IMODE*)>>
    name_hash;

Optimizer::IMODE* liveout2(Optimizer::QUAD* q)
{
    Optimizer::IMODE* rv;
    if (!q)
        return nullptr;
    return q->ans;
}
/*-------------------------------------------------------------------------*/

Optimizer::QUAD* liveout(Optimizer::QUAD* node)
{
    Optimizer::QUAD* outnode;
    outnode = Allocate<Optimizer::QUAD>();
    outnode->dc.opcode = node->dc.opcode;
    outnode->ans = node->ans;
    outnode->dc.v = node->dc.v;
    if (node->livein & IM_LIVELEFT)
        outnode->dc.left = node->dc.left;
    else
        outnode->dc.left = liveout2((Optimizer::QUAD*)node->dc.left);

    if (node->livein & IM_LIVERIGHT)
        outnode->dc.right = node->dc.right;
    else
        outnode->dc.right = liveout2((Optimizer::QUAD*)node->dc.right);
    return outnode;
}

#ifdef DOING_LCSE
int ToQuadConst(Optimizer::IMODE** im)
{
    if (*im && (*im)->mode == i_immed)
    {
        Optimizer::QUAD *rv, temp{};
        if (isintconst((*im)->offset))
        {
            temp.dc.opcode = i_icon;
            temp.dc.v.i = (*im)->offset->i;
        }
        else if (isfloatconst((*im)->offset))
        {
            temp.dc.opcode = i_fcon;
            temp.dc.v.f = (*im)->offset->f;
        }
        else if (isimaginaryconst((*im)->offset))
        {
            temp.dc.opcode = i_imcon;
            temp.dc.v.f = (*im)->offset->f;
        }
        else if (iscomplexconst((*im)->offset))
        {
            temp.dc.opcode = i_cxcon;
            temp.dc.v.c.r = (*im)->offset->c.r;
            temp.dc.v.c.i = (*im)->offset->c.i;
        }
        else
        {
            /*			DIAG("ToQuadConst:  unknown constant type");*/
            /* might get address constants here*/
            return 0;
        }
        rv = nullptr;
        auto it = ins_hash.find(&temp);
        if (it != ins_hash.end())
            rv = it->second;

        if (!rv)
        {
            rv = Allocate<Optimizer::QUAD>();
            *rv = temp;
            rv->ans = tempreg(ISZ_UINT, 0);
            add_intermed(rv);
            ins_hash[rv] = rv;
        }
        *im = (Optimizer::IMODE*)rv;
        return 1; /* it is now not a livein node any more*/
    }
    return 0;
}
#endif
bool usesAddress(Optimizer::IMODE* im)
{
    if (im->offset)
    {
        switch (im->offset->type)
        {
            case Optimizer::se_auto:
            case Optimizer::se_pc:
            case Optimizer::se_absolute:
            case Optimizer::se_global:
            case Optimizer::se_threadlocal:
                return true;
            default:
                return false;
        }
    }
    return false;
}
/*
 * this is the primary local CSE subroutine
 *
 * The steps are:
 *  1) replace any named operand Optimizer::IMODE with the Optimizer::QUAD it refers to.  Otherwise
 *     if there is none set the livein flag for the Optimizer::IMODE so it
 *     can be distinguished from quads later
 *  2) constant fold and algebra
 *  3) look up the resulting quad in the CSE table and replace the
 *     instruction with an assigment if it is there, otherwise
 *     enter the quad in the CSE table
 *  4) convert the resulting quad Optimizer::QUAD members back to Optimizer::IMODE members
 *  5) save the final Optimizer::QUAD back to the names table for use in step 1 of
 *     subsequent instructions
 *
 * if local CSEs are disabled we simply don't put anything in the lookup
 * tables.
 *
 * if a volatile var is on the right-hand side we don't put the
 * CSE in the CSE table.
 *
 * if a variable on the left is volatile we create a temp variable
 * for the result and then assign the volatile to the temp.  This
 * prevents us from using a volatile as an intermediate.
 *
 * by the time we get here, casts will have been assigned unique
 * operand values so they won't be CSE'd.  I may fix it some time in
 * the future.
 *
 * PTR indirections won't be CSE'd because the Optimizer::IMODE structs will be
 * regenerated each time a pointer is indirected.  This is what we want
 * since we can't be sure two pointers don't point to the same thing.
 * if we implement the RESTRICT keyword this will have to change.
 *
 * Yes this does rely on the Optimizer::IMODE addresses being the same each
 * time a variable is used.  IEXPR makes sure the Optimizer::IMODE addresses are
 * constant for each global and local variable, both when used as an
 * address and when used as data.
 */
Optimizer::QUAD* add_dag(Optimizer::QUAD* newQuad)
{
    Optimizer::QUAD* outnode;
#ifdef DOING_LCSE
    Optimizer::QUAD* node;
    /* if the left-hand side is volatile, insert a temp so we can keep
     * going with CSEs
     */
    /*
    if (newQuad->ans && newQuad->ans->vol)
    {
        Optimizer::QUAD *tquad;
        Optimizer::IMODE *treg;
        treg = tempreg(newQuad->ans->size, 0);
        tquad = Allocate<Optimizer::QUAD>();
        tquad->ans = newQuad->ans;
        tquad->dc.left = treg;
        tquad->dc.opcode = i_assn;
        newQuad->ans = treg;
        add_dag(newQuad);
        newQuad = tquad;
    }
    */

    /* Transform the quad structure members from imodes to quads */
    node = nullptr;
    auto it = name_hash.find(&newQuad->dc.left);
    if (it != name_hash.end())
        node = it->second;
    if (node)
    {
        if (node->dc.opcode == i_assn && node->dc.left->mode == i_immed && !node->ans->offset->sp->storeTemp &&
            node->dc.left->size == newQuad->dc.left->size)
        {
            newQuad->dc.left = node->dc.left;
            newQuad->livein |= IM_LIVELEFT;
        }
        else if (node->ans->size == newQuad->dc.left->size && node->ans->bits == newQuad->dc.left->bits)
            newQuad->dc.left = (Optimizer::IMODE*)node;
        else
            newQuad->livein |= IM_LIVELEFT;
    }
    else
    {
        /*		if (!ToQuadConst(&newQuad->dc.left))*/
        newQuad->livein |= IM_LIVELEFT;
    }
    node = nullptr;
    it = name_hash.find(&newQuad->dc.right);
    if (it != name_hash.end())
        node = it->second;
    if (node)
    {
        if (node->dc.opcode == i_assn && node->dc.left->mode == i_immed && node->dc.left->size == newQuad->dc.right->size)
        {
            newQuad->dc.right = node->dc.left;
            newQuad->livein |= IM_LIVERIGHT;
        }
        else if (node->ans->size == newQuad->dc.right->size && node->ans->bits == newQuad->dc.right->bits)
            newQuad->dc.right = (Optimizer::IMODE*)node;
        else
            newQuad->livein |= IM_LIVERIGHT;
    }
    else
    {
        /*		if (!ToQuadConst(&newQuad->dc.right))*/
        newQuad->livein |= IM_LIVERIGHT;
    }

    /* constant folding, now! */
    /*    ConstantFold(newQuad); */

    /* Now replace the CSE or enter it into the table */
    node = nullptr;
    auto it1 = ins_hash.find(newQuad);
    if (it1 != ins_hash.end())
        node = it1->second;

    if (!node || (newQuad->dc.opcode == i_assn && node->ans->size != newQuad->ans->size) || node->ans->bits != newQuad->ans->bits)
    {
        if ((cparams.prm_optimize_for_speed || cparams.prm_optimize_for_size) &&
            !(Optimizer::chosenAssembler->arch->denyopts & DO_NOLCSE))
        {
            /* take care of volatiles by not registering volatile expressions
             * in the CSE table.  At this point a temp var will already exist
             * in the case that a volatile exists as the answer.
             */
            if (newQuad->ans && !newQuad->atomic && (newQuad->dc.opcode != i_assn || newQuad->dc.left->mode != i_immed) &&
                (!newQuad->ans->vol && !newQuad->ans->retval &&
                 (newQuad->ans->size < ISZ_FLOAT || Optimizer::chosenAssembler->arch->hasFloatRegs) &&
                 (!newQuad->dc.left || !(newQuad->livein & IM_LIVELEFT) ||
                  (!newQuad->dc.left->vol &&
                   (newQuad->dc.left->size < ISZ_FLOAT || Optimizer::chosenAssembler->arch->hasFloatRegs))) &&
                 (!newQuad->dc.right || !(newQuad->livein & IM_LIVERIGHT) ||
                  (!newQuad->dc.right->vol &&
                   (newQuad->dc.right->size < ISZ_FLOAT || Optimizer::chosenAssembler->arch->hasFloatRegs)))))
                if (newQuad->dc.opcode != i_add ||
                    (!(newQuad->livein & IM_LIVELEFT) || (newQuad->dc.left && newQuad->dc.left->mode != i_immed)) ||
                    (!(newQuad->livein & IM_LIVERIGHT) || (newQuad->dc.right && newQuad->dc.right->mode != i_immed)))
                {
                    if (newQuad->dc.opcode != i_parmstack)
                        if (newQuad->dc.opcode != i_assn ||
                            (!newQuad->genConflict &&
                             (!(newQuad->livein & IM_LIVELEFT) || newQuad->ans->size == newQuad->dc.left->size)))
                            ins_hash[newQuad] = newQuad;
                }
        }
        /* convert back to a quad structure and generate code */
        node = newQuad;
        outnode = liveout(node);
        outnode->genConflict = newQuad->genConflict;
        outnode->atomic = newQuad->atomic;
        add_intermed(outnode);
    }
    else
    {
        outnode = Allocate<Optimizer::QUAD>();
        outnode->dc.opcode = i_assn;
        outnode->ans = newQuad->ans;
        outnode->dc.left = node->ans;
        outnode->genConflict = newQuad->genConflict;
        outnode->atomic = newQuad->atomic;
        if (outnode->ans != outnode->dc.left)
            add_intermed(outnode);
    }
    /* Save the newQuad node structure for later lookups
     * always save constants even when no LCSE is to be done because it
     * is needed for constant-folding in subsequent instructions
     */
    if ((cparams.prm_optimize_for_speed || cparams.prm_optimize_for_size) &&
        !(Optimizer::chosenAssembler->arch->denyopts & DO_NOLCSE))

    {
        if (newQuad->ans && (newQuad->ans->mode == i_ind || newQuad->ans->offset->type != Optimizer::se_tempref))
            flush_dag(true);
        else if (newQuad->ans /* &&  (newQuad->dc.opcode != i_assn || (newQuad->livein & IM_LIVELEFT)) */
                 && ((cparams.prm_optimize_for_speed || cparams.prm_optimize_for_size) &&
                     ((newQuad->ans->offset->type == Optimizer::se_tempref && newQuad->ans->mode == i_direct) ||
                      node->dc.opcode == i_icon || node->dc.opcode == i_fcon || node->dc.opcode == i_imcon ||
                      node->dc.opcode == i_cxcon)))
        {
            name_hash[&newQuad->ans] = node;
        }
    }
#else
    add_intermed(newQuad);
    outnode = newQuad;
#endif
    return outnode;
}

/*-------------------------------------------------------------------------*/
void flush_dag(bool leaveAddresses)
{
#ifdef DOING_LCSE
    ins_hash.clear();
    if (leaveAddresses)
    {
        for (auto it = name_hash.begin(); it != name_hash.end();)
        {
            auto n = it->second;
            if (n->dc.opcode == i_assn)
            {
                if (n->dc.left->mode == i_immed && usesAddress(n->dc.left))
                    ++it;
                else
                    it = name_hash.erase(it);
            }
            else
            {
                it = name_hash.erase(it);
            }
        }
    }
    else
    {
        name_hash.clear();
    }
#endif
}

/*-------------------------------------------------------------------------*/

void dag_rundown(void)
{
#ifdef DOING_LCSE
    ins_hash.clear();
    name_hash.clear();
#endif
}
}  // namespace Optimizer
