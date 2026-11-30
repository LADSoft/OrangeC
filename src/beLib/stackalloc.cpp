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
#include <cstdlib>
#include <climits>
#include <stack>
#include <algorithm>
#include <iterator>
#include "beinterfdefs.h"
#include <vector>
#include <deque>
#include <map>
#include "irc.h"
#include "iblock.h"
#include "memory.h"
#include "ilive.h"
#include "iconfl.h"
#include <array>
#include <mutex>
#include "ildata.h"
#include "iflowgraph.h"
#include "itemp.h"
#include "atomic.h"
#include "idefines.h"

namespace Optimizer
{
extern ARCH_ASM* chosenAssembler;
int maxAddr;
int lc_maxauto;
unsigned long long regmask;

static void ScanForVar(SimpleExpression* exp)
{
    if (exp)
    {
        if (exp->type == se_auto)
        {
            cacheTempSymbol(exp->sp);
        }
        else if (exp->type != se_tempref)
        {
            ScanForVar(exp->left);
            ScanForVar(exp->right);
        }
    }
}
static void ScanForAnonymousVars(void)
{
    static QUAD* head;
    head = intermed_head;
    while (head)
    {
        if (head->dc.opcode != i_block && head->dc.opcode != i_blockend && head->dc.opcode != i_dbgblock &&
            head->dc.opcode != i_dbgblockend && head->dc.opcode != i_var && head->dc.opcode != i_label &&
            head->dc.opcode != i_line && head->dc.opcode != i_inlineasm)
        {
            if (head->ans)
            {
                ScanForVar(head->ans->offset);
                ScanForVar(head->ans->offset2);
                ScanForVar(head->ans->offset3);
            }
            if (head->dc.left)
            {
                ScanForVar(head->dc.left->offset);
                ScanForVar(head->dc.left->offset2);
                ScanForVar(head->dc.left->offset3);
            }
            if (head->dc.right)
            {
                ScanForVar(head->dc.right->offset);
                ScanForVar(head->dc.right->offset2);
                ScanForVar(head->dc.right->offset3);
            }
        }
        head = head->fwd;
    }
}
static void ScanAutos(SimpleExpression* e)
{
    if (e)
    {
        if (e->type == se_auto)
            e->sp->allocate = true;
        else if (e->type == se_add || e->type == se_sub)
        {
            ScanAutos(e->left);
            ScanAutos(e->right);
        }
    }
}
void AllocateStackSpace(int begin)
/*
 * This allocates space for local variables
 * we do this AFTER the register optimization so that we can
 * avoid allocating space on the stack twice
 */
{
    int maxlvl = -1;
    /* base assignments are at level 0, function body starts at level 1*/
    int max;
    ScanForAnonymousVars();

    for (auto sym : functionVariables)
        if (sym->i >= maxlvl && sym->storage_class != scc_constant)
            maxlvl = sym->i + 1;
    for (auto sym : temporarySymbols)
        if (sym->i >= maxlvl && sym->storage_class != scc_constant)
            maxlvl = sym->i + 1;
    if (maxlvl == -1)
        return;
    std::vector<std::deque<SimpleSymbol*>> queue;
    queue.resize(maxlvl);
    int oldlvl = -1;
    std::map<SimpleSymbol*, int> modes;
    for (auto sym : functionVariables)
    {
        sym->allocate = sym->forceAllocate | sym->inasm;
        if (sym->storage_class != scc_constant)
        {
            int lvl = sym->i;
            queue[lvl].push_back(sym);
            modes[sym] = sym->anonymous ? 2 : (lvl > oldlvl);
        }
    }
    for (auto sym : temporarySymbols)
    {
        sym->allocate = sym->forceAllocate | sym->inasm;
        if (sym->storage_class != scc_constant)
        {
            int lvl = sym->i;
            queue[lvl].push_back(sym);
            modes[sym] = 2;
        }
    }
    // get rid of any variables we don't care about in the output file...
    for (auto head = intermed_head; head; head = head->fwd)
    {
        if (head->dc.opcode != i_block && !head->ignoreMe && head->dc.opcode != i_inlineasm && head->dc.opcode != i_label)
        {
            if (head->ans)
            {
                ScanAutos(head->ans->offset);
                ScanAutos(head->ans->offset2);
                ScanAutos(head->ans->offset3);
            }
            if (head->dc.left)
            {
                ScanAutos(head->dc.left->offset);
                ScanAutos(head->dc.left->offset2);
                ScanAutos(head->dc.left->offset3);
            }
            if (head->dc.right)
            {
                ScanAutos(head->dc.right->offset);
                ScanAutos(head->dc.right->offset2);
                ScanAutos(head->dc.right->offset3);
            }
        }
    }
    bool show = false;
    lc_maxauto = max = begin;

    for (auto&& dq : queue)
    {
        int oldauto = lc_maxauto;
        // we dont do stack compression if we are doing runtime checks
        // so the stack compression got completely broken at some point in the past, the if statement was never true
        // im commenting it out for now since so much testing was done but leaving it in causes static analysis flags.
        //        if (!Optimizer::cparams.prm_stackprotect & (STACK_OBJECT_OVERFLOW | STACK_UNINIT_VARIABLE))
        //            lc_maxauto = max;
        for (auto&& sym : dq)
        {
            if (modes[sym] & 1)  // overlay?
                lc_maxauto = oldauto;
            bool doit;
            if (modes[sym] & 2)
            {
                // compiler-created variable
                doit = sym->storage_class != scc_static && sym->storage_class != scc_constant && !sym->stackblock;
            }
            else
            {
                // declared variable
                doit = !sym->regmode && sym->storage_class != scc_constant &&
                       (sym->storage_class == scc_auto || sym->storage_class == scc_register) && sym->allocate && !sym->anonymous;
            }
            if (sym->allocate && sym->offset == 0 && sym->tp->size)
            {
                int val;
                lc_maxauto += sym->tp->size;
                if ((sym->tp->isarray || sym->tp->type == st_struct || sym->tp->type == st_union || sym->tp->type == st_class) &&
                    (Optimizer::cparams.prm_stackprotect & STACK_OBJECT_OVERFLOW))
                {
                    // make a canary on each such variables, that will be checked for buffer overflow...
                    lc_maxauto += chosenAssembler->arch->type_sizes->a_addr;
                }
                if (sym->tp->isatomic && needsAtomicLockFromISZ(sym->tp->sizeFromType))
                {
                    lc_maxauto += ATOMIC_FLAG_SPACE;
                }
                val = lc_maxauto % sym->align;
                if (val != 0)
                    lc_maxauto += sym->align - val;
                if (sym->tp->type == st_struct || sym->tp->type == st_union || sym->tp->type == st_class)
                    if (lc_maxauto % chosenAssembler->arch->stackalign)
                        lc_maxauto += chosenAssembler->arch->stackalign - lc_maxauto % chosenAssembler->arch->stackalign;
                sym->offset = -lc_maxauto;
                if (lc_maxauto > max)
                    max = lc_maxauto;
            }
            oldauto = max;
        }
    }
    for (auto sym : temporarySymbols)
    {
        if (sym->stackblock)
        {
            sym->offset -= max;
        }
    }

    lc_maxauto = max;
    if (cparams.prm_stackalign)
    {
        int n = lc_maxauto + chosenAssembler->arch->retblocksize;
        if (n % cparams.prm_stackalign)
            lc_maxauto += cparams.prm_stackalign - n % cparams.prm_stackalign;
    }
    else
    {
        if (lc_maxauto % chosenAssembler->arch->stackalign)
            lc_maxauto += chosenAssembler->arch->stackalign - lc_maxauto % chosenAssembler->arch->stackalign;
    }
}
void FillInPrologue(QUAD* head, SimpleSymbol* funcsp)
{
    IMODE *ip, *ip1;
    if ((cparams.prm_cplusplus && cparams.prm_xcept) || lc_maxauto || funcsp->hasParams)
        regmask |= FRAME_FLAG_NEEDS_FRAME;
    if (regmask || lc_maxauto || (funcsp->syms && ((SimpleSymbol*)funcsp->syms->data)->tp->type != st_void))
        regmask |= FRAME_FLAG_NEEDS_FRAME;
    while (head->dc.opcode != i_prologue)
    {
        head = head->fwd;
    }
    head->dc.left = ip = make_immed(ISZ_UINT, regmask);
    head->dc.right = ip1 = make_immed(ISZ_UINT, lc_maxauto);
    while (head && head->dc.opcode != i_epilogue)
    {
        head = head->fwd;
    }
    if (head)
    {
        head->dc.left = ip;
        head->dc.right = ip1;
    }
}
}  // namespace Optimizer
