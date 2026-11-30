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
 * icode peep optimizer
 *
 * Does branch optimizationns of various sorts
 */
#include <cstdio>
#include <cstdlib>
#include <unordered_set>
#include "beinterfdefs.h"
#include "iblock.h"
#include "itemp.h"
#include "memory.h"
#include "ilive.h"
#include "iflowgraph.h"
#include "ipeep.h"
#include "idefines.h"
#include "ildata.h"

namespace Optimizer
{
extern ARCH_ASM* chosenAssembler;

void peepini(void) {}

static void scan_gotos(QUAD* head)
/*
 * make a list of goto statements
 */
{
    while (head)
    {
        switch (head->dc.opcode)
        {
            case i_jbite:
            case i_jbitne:
            case i_jc:
            case i_jnc:
            case i_jbe:
            case i_ja:
            case i_je:
            case i_jne:
            case i_jge:
            case i_jg:
            case i_jle:
            case i_jl:
                if (head->dc.left->mode == i_immed && head->dc.right->mode == i_immed && architecture != ARCHITECTURE_MSIL)
                {
                    if (isintconst(head->dc.left->offset) && isintconst(head->dc.right->offset))
                    {
                        long long l = head->dc.left->offset->i;
                        long long r = head->dc.right->offset->i;
                        int ok;
                        switch (head->dc.opcode)
                        {
                            case i_jc:
                                ok = (unsigned long long)l < (unsigned long long)r;
                                break;
                            case i_jnc:
                                ok = (unsigned long long)l >= (unsigned long long)r;
                                break;
                            case i_jbe:
                                ok = (unsigned long long)l <= (unsigned long long)r;
                                break;
                            case i_ja:
                                ok = (unsigned long long)l > (unsigned long long)r;
                                break;
                            case i_je:
                                ok = l == r;
                                break;
                            case i_jne:
                                ok = l != r;
                                break;
                            case i_jge:
                                ok = l >= r;
                                break;
                            case i_jg:
                                ok = l > r;
                                break;
                            case i_jle:
                                ok = l <= r;
                                break;
                            case i_jl:
                                ok = l < r;
                                break;
                            default:
                                break;
                        }
                        if (ok)
                        {
                            head->dc.opcode = i_goto;
                            head->dc.left = head->dc.right = nullptr;
                            head->temps &= ~(TEMP_LEFT | TEMP_RIGHT);
                        }
                        else
                            RemoveInstruction(head);
                    }
                }
                break;
            case i_swbranch:
            case i_coswitch:
            case i_goto:
            case i_cmpblock:
                break;
            default:
                break;
        }
        head = head->fwd;
    }
}

/*-------------------------------------------------------------------------*/

static void KillBranchToNext(Block* b, QUAD* head)
/*
 * branches to the next statement get wiped
 */
{
    QUAD* temp;
    (void)b;
    while (true)
    {
        switch (head->dc.opcode)
        {
            case i_jbite:
            case i_jbitne:
            case i_jc:
            case i_jnc:
            case i_jbe:
            case i_ja:
            case i_je:
            case i_jne:
            case i_jge:
            case i_jg:
            case i_jle:
            case i_jl:
            case i_cmpblock:
            case i_goto:
                if (head->dc.opcode != i_goto && architecture == ARCHITECTURE_MSIL)
                    return;
                temp = head->fwd;
                while (temp && (temp->dc.opcode == i_label || temp->ignoreMe || temp->dc.opcode == i_block ||
                                temp->dc.opcode == i_blockend))
                {
                    if (temp->dc.opcode == i_label && temp->dc.v.label == head->dc.v.label)
                    {
                        RemoveInstruction(head);
                        return;
                    }
                    temp = temp->fwd;
                }
            default:
                return;
        }
    }
}

static void KillDupGoto(Block* b, QUAD* head)
{
    (void)b;
    head = head->fwd;
    while (head && head->dc.opcode != i_label)
    {
        if (head->dc.opcode != i_block && head->dc.opcode != i_blockend && head->dc.opcode != i_dbgblock &&
            head->dc.opcode != i_dbgblockend && head->dc.opcode != i_var && head->dc.opcode != i_label && !head->ignoreMe)
            RemoveInstruction(head);
        head = head->fwd;
    }
}
void weed_goto(void)
{
    bool killing = false;
    QUAD* head = intermed_head;
    Block* b = head->block;
    while (head)
    {
        QUAD* next = head->fwd;
        if (head->block != b)
        {
            killing = false;
            b = head->block;
        }
        if (killing)
        {
            if (head->dc.opcode != i_block && head->dc.opcode != i_blockend && head->dc.opcode != i_dbgblock &&
                head->dc.opcode != i_dbgblockend && head->dc.opcode != i_var && head->dc.opcode != i_label && !head->ignoreMe)
                RemoveInstruction(head);
        }
        else if (head->dc.opcode == i_goto || head->dc.opcode == i_computedgoto)
            killing = true;
        head = next;
    }
}
/*-------------------------------------------------------------------------*/

void KillLabeledGoto(Block* b, QUAD* head)
/*
 * if any goto goes to a label which is immediately followed by a goto,
 * replaces the original goto label with the new label annd possibly
 * get rid of the labeled goto if it is preceded by another goto
 */
{
    QUAD* newhead;
    BLOCKLIST *bl, **bt;
    int oldlabel = head->dc.v.label;
    (void)b;
    newhead = head->fwd;
    /* look for following goto */
    while (newhead && (newhead->ignoreMe || newhead->dc.opcode == i_block))
        newhead = newhead->fwd;
    if (!newhead)
        return;
    if (newhead->dc.opcode != i_goto)
        return;
    bt = &newhead->block->pred;
    while (*bt)
    {
        QUAD* tail = (*bt)->block->tail;
        tail = beforeJmp(tail, false);
        switch (tail->dc.opcode)
        {
            case i_goto:
                if (tail->dc.v.label == oldlabel)
                {
                    tail->dc.v.label = newhead->dc.v.label;
                    KillBranchToNext(tail->block, tail);
                }
                break;
            case i_jbite:
            case i_jbitne:
            case i_jc:
            case i_jnc:
            case i_jbe:
            case i_ja:
            case i_je:
            case i_jne:
            case i_jge:
            case i_jg:
            case i_jle:
            case i_jl:
            case i_cmpblock:
                if (tail->dc.v.label == oldlabel)
                {
                    tail->dc.v.label = newhead->dc.v.label;
                    KillBranchToNext(tail->block, tail);
                }
                break;
            case i_coswitch:
                /* can't do this op because the BE needs the original label for bingen
                                do
                                {
                                    if (tail->dc.v.label == oldlabel)
                                    {
                                        tail->dc.v.label = newhead->dc.v.label;
                                        KillBranchToNext(tail->block, tail);
                                    }
                                    tail = tail->fwd;
                                } while (tail->dc.opcode == i_swbranch);
                */
                break;
            default:
                break;
        }
        bt = &(*bt)->next;
    }
}

/*-------------------------------------------------------------------------*/

void KillJumpover(Block* b, QUAD* head)
/*
 * Conditional jumps over gotos get squashed here
 */
{
    i_ops newtype;
    QUAD* newhead = head->fwd;
    (void)b;
    while (newhead->dc.opcode == i_block || newhead->dc.opcode == i_blockend || newhead->dc.opcode == i_dbgblock ||
           newhead->dc.opcode == i_dbgblockend || newhead->ignoreMe)
    {
        newhead = newhead->fwd;
    }
    /* if followed by while will be voided by intervening labels */
    if (newhead->dc.opcode == i_goto)
    {
        QUAD* fwd = newhead->fwd;
        while (fwd->dc.opcode == i_block || fwd->dc.opcode == i_blockend || newhead->dc.opcode == i_dbgblock ||
               newhead->dc.opcode == i_dbgblockend || fwd->dc.opcode == i_label || fwd->ignoreMe)
        {
            if (fwd->dc.opcode == i_label && head->dc.v.label == fwd->dc.v.label)
                break;
            fwd = fwd->fwd;
        }

        if (fwd->dc.opcode != i_label)
            return;
        /* if it was a goto and we are branching around it,
         * swap the conditional type and
         * put the new label in the goto statement
         */
        head->dc.v.label = newhead->dc.v.label;
        RemoveInstruction(newhead);
        bool dontProcess = false;
        switch (head->dc.opcode)
        {
            case i_jc:
                newtype = i_jnc;
                break;
            case i_jnc:
                newtype = i_jc;
                break;
            case i_jbe:
                newtype = i_ja;
                break;
            case i_ja:
                newtype = i_jbe;
                break;
            case i_je:
                newtype = i_jne;
                break;
            case i_jne:
                newtype = i_je;
                break;
            case i_jbite:
                newtype = i_jbitne;
                break;
            case i_jbitne:
                newtype = i_jbite;
                break;
            case i_jge:
                newtype = i_jl;
                break;
            case i_jg:
                newtype = i_jle;
                break;
            case i_jle:
                newtype = i_jg;
                break;
            case i_jl:
                newtype = i_jge;
                break;
            default:
                dontProcess = true;
                break;
        }
        if (!dontProcess)
        {
            /* remove the goto */
            head->dc.opcode = newtype;
            while (1)
            {
                while (newhead && (newhead->dc.opcode == i_block || newhead->ignoreMe || newhead->dc.opcode == i_dbgblock ||
                                   newhead->dc.opcode == i_dbgblockend || newhead->dc.opcode == i_blockend))
                {
                    newhead = newhead->fwd;
                }
                if (!newhead || newhead->dc.opcode != i_goto)
                    break;
                RemoveInstruction(newhead);
                newhead = newhead->fwd;
            }
        }
    }
}
static int PeepAssn(std::unordered_set<int>& occursInAbnormal, Block* b, QUAD* head, bool branches)
{
    (void)b;
    if (head->temps == (TEMP_LEFT | TEMP_ANS) && !(head->dc.right) && head->dc.left->size == head->ans->size &&
        head->dc.left->mode == i_direct && head->ans->mode == i_direct && !head->dc.left->bits)
    {
        int t0 = head->ans->offset->sp->i;
        int t1 = head->dc.left->offset->sp->i;
        if (occursInAbnormal.find(t0) == occursInAbnormal.end() && occursInAbnormal.find(t1) == occursInAbnormal.end())
        {
            if (t0 == t1)
            {
                RemoveInstruction(head);
                return -1;
            }
        }
    }

    // so originally we had optimized size conversions as well
    // but it was a little buggy and really there was no point anyway since the IRC and SSA routines will remove copies if
    // possible...
    return 0;
}
bool matchesTempRef(SimpleExpression* e, QUAD* q)
{
    if (q->ans)
    {
        if ((q->ans->offset && equalnode(e, q->ans->offset)) || (q->ans->offset2 && equalnode(e, q->ans->offset2)))
            return true;
    }
    if (q->dc.left)
    {
        if ((q->dc.left->offset && equalnode(e, q->dc.left->offset)) || (q->dc.left->offset2 && equalnode(e, q->dc.left->offset2)))
            return true;
    }
    if (q->dc.right)
    {
        if ((q->dc.right->offset && equalnode(e, q->dc.right->offset)) ||
            (q->dc.right->offset2 && equalnode(e, q->dc.right->offset2)))
            return true;
    }
    return false;
}
static int PeepParm(Block* b, QUAD* head)
{
    if ((head->temps & TEMP_LEFT) && head->dc.left->size < ISZ_FLOAT &&
        sizeFromISZ(head->dc.left->size) == chosenAssembler->arch->parmwidth)
    {
        if (head->back->dc.opcode == i_assn)
        {
            if (equalimode(head->back->ans, head->dc.left) && head->dc.left->size == head->back->dc.left->size &&
                !head->back->fastcall)
            {
                bool doit = true;
                auto quad = head->fwd;
                int parmcount = 0;
                do
                {
                    if (quad == b->tail->fwd)
                    {
                        return 0;
                    }
                    if (!quad->ignoreMe)
                    {
                        if (matchesTempRef(head->dc.left->offset, quad))
                        {
                            doit = false;
                        }
                        if (quad->dc.opcode == i_parm)
                            ++parmcount;
                    }
                    quad = quad->fwd;
                } while (doit && quad->dc.opcode != i_gosub);

                if (doit && (parmcount || !head->memberCall))
                {
                    doit = false;
                    if (head->back->dc.left->mode == i_immed)
                    {
                        if (chosenAssembler->arch->preferopts & OPT_PUSHIMM)
                        {
                            doit = isintconst(head->back->dc.left->offset);
                        }
                        if (!doit && (chosenAssembler->arch->preferopts & OPT_PUSHADDR))
                        {
                            switch (head->back->dc.left->offset->type)
                            {
                                case se_absolute:
                                case se_auto:
                                case se_global:
                                case se_pc:
                                case se_labcon:
                                    doit = true;
                                    break;
                            }
                        }
                    }
                    else if (head->back->dc.left->mode == i_ind || head->back->dc.left->mode == i_direct)
                    {
                        doit = true;
                    }
                    if (head->back->runtimeData)
                        doit = false;
                    if (head->back->dc.left->bits)
                        doit = false;
                    if (doit)
                    {
                        if (!(head->liveRegs & (1 << head->leftColor)))
                        {
                            head->dc.left = head->back->dc.left;
                            head->scaleColor = head->back->scaleColor;
                            head->leftColor = head->back->leftColor;
                            if ((!head->dc.left->offset || head->dc.left->offset->type != se_tempref) &&
                                (!head->dc.left->offset2 || head->dc.left->offset2->type != se_tempref))
                                head->temps &= ~TEMP_LEFT;
                            RemoveInstruction(head->back);
                            return -1;
                        }
                    }
                }
            }
        }
    }
    return 0;
}
/*-------------------------------------------------------------------------*/
static void MergeSetxx(Block* b, QUAD* head)
{
    if (head->dc.opcode == i_je || head->dc.opcode == i_jne)
    {
        if (head->temps == TEMP_LEFT && head->dc.left->mode == i_direct)
        {
            if (head->dc.right->mode == i_immed &&
                ((head->dc.right->offset->type == se_i || head->dc.right->offset->type == se_ui) && head->dc.right->offset->i == 0))
            {
                int lab = -1;
                QUAD* find = head->back;
                int tn = head->dc.left->offset->sp->i;
                while (true)
                {
                    if (find->dc.opcode == i_label)
                    {
                        if (find->retcount != 1)
                            break;
                        lab = find->dc.v.label;
                    }
                    if (!find->ignoreMe && find->dc.opcode != i_block && find->dc.opcode != i_blockend &&
                        find->dc.opcode != i_label)
                    {
                        if (find->dc.opcode == i_goto)
                        {
                            if (find->dc.v.label != lab)
                                break;
                        }
                        else if (find->dc.opcode == i_assn)
                        {
                            if (find->temps == (TEMP_LEFT | TEMP_ANS) && find->ans->mode == i_direct &&
                                find->ans->offset->sp->i == tn && find->dc.left->mode == i_direct)
                            {
                                tn = find->dc.left->offset->sp->i;
                            }
                            else
                            {
                                break;
                            }
                        }
                        else if (find->dc.opcode >= i_setbitne && find->dc.opcode <= i_setge && (head->temps & TEMP_ANS) &&
                                 head->ans->offset->sp->i == tn)
                        {
                            i_ops newtype;
                            if (head->dc.opcode == i_je)
                            {
                                switch (find->dc.opcode)
                                {
                                    case i_setbite:
                                        newtype = i_jbite;
                                        break;
                                    case i_setbitne:
                                        newtype = i_jbitne;
                                        break;
                                    case i_setc:
                                        newtype = i_jnc;
                                        break;
                                    case i_setnc:
                                        newtype = i_jc;
                                        break;
                                    case i_setbe:
                                        newtype = i_ja;
                                        break;
                                    case i_seta:
                                        newtype = i_jbe;
                                        break;
                                    case i_sete:
                                        newtype = i_jne;
                                        break;
                                    case i_setne:
                                        newtype = i_je;
                                        break;
                                    case i_setge:
                                        newtype = i_jl;
                                        break;
                                    case i_setg:
                                        newtype = i_jle;
                                        break;
                                    case i_setle:
                                        newtype = i_jg;
                                        break;
                                    case i_setl:
                                        newtype = i_jge;
                                        break;
                                    default:
                                        break;
                                }
                            }
                            else if (head->dc.opcode == i_jne)
                            {
                                switch (find->dc.opcode)
                                {
                                    case i_setbite:
                                        newtype = i_jbite;
                                        break;
                                    case i_setbitne:
                                        newtype = i_jbitne;
                                        break;
                                    case i_setnc:
                                        newtype = i_jnc;
                                        break;
                                    case i_setc:
                                        newtype = i_jc;
                                        break;
                                    case i_seta:
                                        newtype = i_ja;
                                        break;
                                    case i_setbe:
                                        newtype = i_jbe;
                                        break;
                                    case i_setne:
                                        newtype = i_jne;
                                        break;
                                    case i_sete:
                                        newtype = i_je;
                                        break;
                                    case i_setl:
                                        newtype = i_jl;
                                        break;
                                    case i_setle:
                                        newtype = i_jle;
                                        break;
                                    case i_setg:
                                        newtype = i_jg;
                                        break;
                                    case i_setge:
                                        newtype = i_jge;
                                        break;
                                    default:
                                        break;
                                }
                            }
                            head->dc.opcode = newtype;
                            head->dc.left = find->dc.left;
                            head->dc.right = find->dc.right;
                            head->temps = find->temps & ~TEMP_ANS;
                            break;
                        }
                        else
                        {
                            break;
                        }
                    }
                    find = find->back;
                }
            }
        }
    }
}
static void PeepCompare(Block* b, QUAD* head)
{
    if ((head->temps & TEMP_LEFT) && head->dc.left->mode == i_direct)
    {
        int temp = head->dc.left->offset->sp->i;
        if (!liveOutTemps[b->blocknum].isset(temp))
        {
            auto ins = InstructionDefinesSsa[temp];
            if (ins && head->block == ins->block && ins->dc.opcode == i_assn && (ins->temps & TEMP_LEFT) &&
                ins->dc.left->mode == i_direct)
            {
                if (ins->ans->size == ins->dc.left->size)
                    head->dc.left = ins->dc.left;
            }
        }
    }
    if ((head->temps & TEMP_RIGHT) && head->dc.right->mode == i_direct)
    {
        int temp = head->dc.right->offset->sp->i;
        if (!liveOutTemps[b->blocknum].isset(temp))
        {
            auto ins = InstructionDefinesSsa[temp];
            if (ins && head->block == ins->block && ins->dc.opcode == i_assn && (ins->temps & TEMP_LEFT) &&
                ins->dc.left->mode == i_direct)
            {
                if (ins->ans->size == ins->dc.left->size)
                    head->dc.right = ins->dc.left;
            }
        }
    }
}
static void peep_bitcandidate(QUAD* head, bool set)
{
    if (Optimizer::chosenAssembler->arch->denyopts & DO_NOBITINS)
        return;
    if (!(head->temps & TEMP_ANS) || head->ans->mode != i_direct || abs(head->ans->size) > chosenAssembler->arch->compatibleIntSize)
        return;
    if ((head->temps & TEMP_LEFT) && head->dc.left->mode == i_direct)
        return;
    auto candidate = head->dc.right;
    bool foundnot = false;
    while (candidate && candidate->mode == i_direct && candidate->offset->type == se_tempref)
    {
        QUAD* ip = InstructionDefinesSsa[candidate->offset->sp->i];
        if (!ip)
            return;
        if (ip->dc.opcode == i_not)
        {
            foundnot = true;
            candidate = ip->dc.left;
        }
        else if (ip->dc.opcode == i_lsl && ip->dc.left->mode == i_immed && ip->dc.left->offset->i == 1)
        {
            if (foundnot == set)
                return;
            if ((ip->temps & TEMP_RIGHT) && ip->dc.right->mode == i_direct)
            {
                int i = head->ans->offset->sp->i;
                auto ip1 = InstructionDefinesSsa[ip->dc.right->offset->sp->i];
                switch (head->fwd->dc.opcode)
                {
                    case i_je:
                        // this next gets around a conflict that was generated for the x86...
                        if (ip1 && (ip1->temps & TEMP_LEFT))
                            head->dc.right = ip1->dc.left;
                        else
                            head->dc.right = ip->dc.right;
                        head->dc.opcode = i_jbite;
                        head->dc.v.label = head->fwd->dc.v.label;
                        RemoveInstruction(head->fwd);
                        head->temps &= ~TEMP_ANS;
                        head->ans = nullptr;
                        if (head->temps & TEMP_RIGHT)
                        {
                            auto reg = InitTempOpt(ISZ_UINT, ISZ_UINT);

                            QUAD* ins = Allocate<QUAD>();
                            ins->dc.opcode = i_assn;
                            ins->ans = reg;
                            ins->dc.left = head->dc.right;
                            head->dc.right = reg;
                            ins->temps = TEMP_LEFT | TEMP_ANS;
                            InsertInstruction(head->back, ins);
                        }
                        break;
                    case i_jne:
                        // this next gets around a conflict that was generated for the x86...
                        if (ip1 && (ip1->temps & TEMP_LEFT))
                            head->dc.right = ip1->dc.left;
                        else
                            head->dc.right = ip->dc.right;
                        head->dc.opcode = i_jbitne;
                        head->dc.v.label = head->fwd->dc.v.label;
                        RemoveInstruction(head->fwd);
                        head->temps &= ~TEMP_ANS;
                        head->ans = nullptr;
                        if (head->temps & TEMP_RIGHT)
                        {
                            auto reg = InitTempOpt(ISZ_UINT, ISZ_UINT);

                            QUAD* ins = Allocate<QUAD>();
                            ins->dc.opcode = i_assn;
                            ins->ans = reg;
                            ins->dc.left = head->dc.right;
                            head->dc.right = reg;
                            ins->temps = TEMP_LEFT | TEMP_ANS;
                            InsertInstruction(head->back, ins);
                        }
                        break;
                    default:
                        auto ip = head->fwd;
                        while (ip && ip->fwd && ip->fwd->dc.opcode != i_block)
                        {
                            // both stored and loaded
                            if (ip->dc.left == head->ans)
                            {
                                if (equalimode(ip->ans, head->dc.left))
                                {
                                    // this next gets around a conflict that was generated for the x86...
                                    if (ip1 && (ip1->temps & TEMP_LEFT))
                                        head->dc.right = ip1->dc.left;
                                    else
                                        head->dc.right = ip->dc.right;
                                    head->dc.opcode = set ? i_bitset : i_bitclr;
                                    // this is an x86 optimization.   We will move it at some point later....
                                    // bit load/store need to be done in a register for speed reasons...
                                    if (!(head->temps & TEMP_LEFT) || head->dc.left->mode != i_direct)
                                    {
                                        auto reg = InitTempOpt(head->dc.left->size, head->dc.left->size);

                                        QUAD* ins = Allocate<QUAD>();
                                        ins->dc.opcode = i_assn;
                                        ins->ans = reg;
                                        ins->dc.left = head->dc.left;
                                        ins->temps |= TEMP_ANS;
                                        if (head->temps & TEMP_ANS)
                                            ins->temps |= TEMP_LEFT;
                                        InsertInstruction(head->back, ins);

                                        ins = Allocate<QUAD>();
                                        ins->dc.opcode = i_assn;
                                        ins->ans = head->dc.left;
                                        ins->dc.left = reg;
                                        ins->temps |= TEMP_LEFT;
                                        if (head->temps & TEMP_ANS)
                                            ins->temps |= TEMP_ANS;
                                        InsertInstruction(head, ins);
                                        head->dc.left = reg;
                                        head->temps |= TEMP_LEFT;
                                    }
                                    else if (head->temps & TEMP_RIGHT)
                                    {
                                        auto reg = InitTempOpt(ISZ_UINT, ISZ_UINT);

                                        QUAD* ins = Allocate<QUAD>();
                                        ins->dc.opcode = i_assn;
                                        ins->ans = reg;
                                        ins->dc.left = head->dc.right;
                                        head->dc.right = reg;
                                        ins->temps = TEMP_LEFT | TEMP_ANS;
                                        InsertInstruction(head->back, ins);
                                    }
                                    head->ans = nullptr;
                                    head->temps &= ~TEMP_ANS;
                                    RemoveInstruction(ip);
                                }
                                break;
                            }
                            ip = ip->fwd;
                        }
                        break;
                }
            }
            return;
        }
        else if (ip->dc.opcode == i_assn)
        {
            if (ip->temps & TEMP_LEFT)
                candidate = ip->dc.left;
            else
                return;
        }
        else
        {
            return;
        }
    }
}
static void PeepStructuredBit(QUAD* head)
{
    if (head->ans->bits == 1 && abs(head->ans->size) <= chosenAssembler->arch->compatibleIntSize)
    {
        if (head->dc.left->mode == i_immed)
        {
            int shlcount = head->ans->startbit;
            int state = head->dc.left->offset->i;
            // this is an x86 optimization.   We will move it at some point later....
            // bit load/store need to be done in a register for speed reasons...
            if (!(head->temps & TEMP_LEFT) || head->dc.left->mode != i_direct)
            {
                auto reg = InitTempOpt(head->dc.left->size, head->dc.left->size);
                IMODE* pos = Allocate<IMODE>();
                *pos = *head->ans;
                pos->bits = pos->startbit = 0;
                QUAD* ins = Allocate<QUAD>();
                ins->dc.opcode = i_assn;
                ins->ans = reg;
                ins->dc.left = pos;
                ins->temps |= TEMP_ANS;
                if (head->temps & TEMP_ANS)
                    ins->temps |= TEMP_LEFT;
                InsertInstruction(head->back, ins);

                ins = Allocate<QUAD>();
                ins->dc.opcode = i_assn;
                ins->ans = pos;
                ins->dc.left = reg;
                ins->temps |= TEMP_LEFT;
                if (head->temps & TEMP_ANS)
                    ins->temps |= TEMP_ANS;
                InsertInstruction(head, ins);
                head->dc.left = reg;
                head->temps |= TEMP_LEFT;
            }
            else
            {
                head->dc.left = head->ans;
                if (head->temps & TEMP_ANS)
                    head->temps |= TEMP_LEFT;
            }
            head->dc.right = Optimizer::make_immed(head->dc.left->size, shlcount);
            head->dc.opcode = state ? i_bitset : i_bitclr;
            head->ans = nullptr;
            if (head->temps & TEMP_ANS)
                head->temps |= TEMP_LEFT;
            else
                head->temps &= ~TEMP_LEFT;
            head->temps &= ~(TEMP_ANS | TEMP_RIGHT);
        }
    }
    else if (head->dc.left->bits == 1 && head->dc.left->mode != i_immed && !head->ans->bits)
    {
        head->dc.opcode = i_bitload;
    }
}

static bool peep(std::unordered_set<int>& occursInAbnormal, Block* b, bool branches, bool dontOptimizeFunction)
/*
 * ICODE peep main routine
 */
{
    QUAD* head = b->head;
    BLOCKLIST* bl;
    bool changed = false;
    if (b->visiteddfst)
        return changed;
    b->visiteddfst = true;
    while (head != b->tail->fwd)
    {
        int rv = false;
        switch (head->dc.opcode)
        {
            case i_goto:
                if (branches && !dontOptimizeFunction)
                {
                    KillDupGoto(b, head);
                    KillBranchToNext(b, head);
                }
                break;
            case i_jc:
            case i_jnc:
            case i_jbe:
            case i_ja:
            case i_je:
            case i_jne:
            case i_jge:
            case i_jg:
            case i_jle:
            case i_jl:
            case i_jbite:
            case i_jbitne:
                if (architecture != ARCHITECTURE_MSIL)
                {
                    MergeSetxx(b, head);
                    PeepCompare(b, head);
                }

                if (branches && !dontOptimizeFunction)
                {
                    KillJumpover(b, head);
                    KillBranchToNext(b, head);
                }
                break;
            case i_label:
                if (branches && !(chosenAssembler->arch->denyopts & DO_NOBRANCHTOBRANCH))
                {
                    KillLabeledGoto(b, head);
                }
                break;
            case i_nop: /* just kill it */
                if (!head->alwayslive)
                    RemoveInstruction(head);
                break;
            case i_assn:
                rv = PeepAssn(occursInAbnormal, b, head, branches);
                PeepStructuredBit(head);
                break;
            case i_parm:
                if (branches && architecture != ARCHITECTURE_MSIL)
                {
                    rv = PeepParm(b, head);
                }
                break;
            case i_and:
                peep_bitcandidate(head, false);
                break;
            case i_or:
                peep_bitcandidate(head, true);
                break;
            default:
                break;
        }
        changed |= !!rv;
        if (rv <= 0)
            head = head->fwd;
    }
    return changed;
}
static void scan_abnormal(std::unordered_set<int>& occursInAbnormal)
{
    int i;
    for (i = exitBlock; i < blockCount; i++)
    {
        if (blockArray[i] && blockArray[i]->critical && blockArray[i]->succ)
        {
            Block* b = blockArray[i]->succ->block;
            QUAD* head = b->head->fwd;
            while (head != b->tail->fwd && (head->ignoreMe || head->dc.opcode == i_label))
                head = head->fwd;
            while (head != b->tail->fwd && head->dc.opcode == i_phi)
            {
                PHIDATA* pd = head->dc.v.phi;
                struct _phiblock* pb = pd->temps;
                while (pb && pb->block != blockArray[i])
                    pb = pb->next;
                occursInAbnormal.insert(pd->T0);
                if (pb)  // should never be null...
                {
                    occursInAbnormal.insert(pb->Tn);
                }
                head = head->fwd;
            }
        }
    }
}
void peep_icode(bool branches, bool dontOptimizeFunction)
{
    int i;
    bool changed;
    std::unordered_set<int> occursInAbnormal;
    scan_gotos(intermed_head);
    scan_abnormal(occursInAbnormal);
    for (i = 0; i < blockCount; i++)
        if (blockArray[i])
            blockArray[i]->visiteddfst = false;

    do
    {
        changed = false;
        for (i = 0; i < blockCount; i++)
            if (blockArray[i])
                changed |= peep(occursInAbnormal, blockArray[i], branches, dontOptimizeFunction);
    } while (changed);
}
}  // namespace Optimizer
