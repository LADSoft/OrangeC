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
 * iflow.c
 *
 * create flow graph and dominator tree
 */
/* Define this to get a dump of the flow graph and dominator tree
 * These are dumped into ccfg.$$$
 */
#include <cstdio>
#include <malloc.h>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include "beinterfdefs.h"
#include "iblock.h"
#include "iflowgraph.h"
#include "memory.h"
#include "ilive.h"
#include <algorithm>
#include <functional>
#include "idefines.h"
#include "ildata.h"
namespace Optimizer
{

static void unlinkBlock(Block* succ, Block* pred);

static void removeBlock(Block* block)
{
    QUAD* head = block->head;
    while (head)
    {
        switch (head->dc.opcode)
        {
            case i_label:
            case i_line:
            case i_block:
            case i_dbgblock:
            case i_dbgblockend:
                break;
            default:
                RemoveInstruction(head);
                head = head->back;
                break;
        }
        if (head == block->tail)
            head = nullptr;
        else
            head = head->fwd;
    }
}
void removeDeadBlocks(std::unordered_set<int>& brs, Block* back, Block* b)
{
    if (b->temp)
        return;
    b->temp = true;
    // if marked the block wasn't visitied so we can remove it...
    if (brs.find(b->blocknum) == brs.end() && b->blocknum != exitBlock)
    {
        BLOCKLIST* bl2 = b->succ;
        while (bl2)
        {
            removeDeadBlocks(brs, b, bl2->block);
            if (!bl2->block->dead)
            {
                BLOCKLIST** bl3 = &bl2->block->pred;
                int n = 0;
                while (*bl3)
                {
                    if ((*bl3)->block == b)
                    {
                        QUAD* head = bl2->block->head->fwd;
                        *bl3 = (*bl3)->next;
                        while (head != bl2->block->tail->fwd && (head->dc.opcode == i_label || head->ignoreMe))
                        {
                            head = head->fwd;
                        }
                        while (head->dc.opcode == i_phi && head != bl2->block->tail->fwd)
                        {
                            PHIDATA* pd = head->dc.v.phi;
                            struct _phiblock** pb = &pd->temps;
                            int i;
                            for (i = 0; i < n; i++, pb = &(*pb)->next)
                                ;
                            (*pb) = (*pb)->next;
                            head = head->fwd;
                        }
                        break;
                    }
                    n++;
                    bl3 = &(*bl3)->next;
                }
            }
            bl2 = bl2->next;
        }
        if (cparams.prm_cplusplus)
            MoveLabelsToExit(b);
        removeBlock(b);
        //        b->head->fwd = b->tail->fwd;
        //        b->tail->fwd->back = b->head;
        b->tail = b->head;
        b->succ = b->pred = nullptr;
        b->dead = true;
        b->critical = false;
        blockArray[b->blocknum] = nullptr;
    }
    else
    {
        QUAD* head;
        int n = 0;
        BLOCKLIST** bl = &b->pred;
        while (bl)
        {
            if ((*bl)->block == back)
            {
                *bl = (*bl)->next;
                break;
            }
            n++;
            bl = &(*bl)->next;
        }

        head = b->head->fwd;
        while (head != b->tail->fwd && (head->dc.opcode == i_label || head->ignoreMe))
        {
            head = head->fwd;
        }
        while (head->dc.opcode == i_phi && head != b->tail->fwd)
        {
            PHIDATA* pd = head->dc.v.phi;
            struct _phiblock** pb = &pd->temps;
            int i;
            for (i = 0; i < n; i++, pb = &(*pb)->next)
                ;
            (*pb) = (*pb)->next;
            head = head->fwd;
        }
    }
}
/* SSA doesn't work well when there are dead paths */
void removeDeadBlock(Block* b)
{
    if (b->pred == nullptr && !b->alwayslive)
    {
        BLOCKLIST* bl = b->succ;
        while (bl)
        {
            unlinkBlock(bl->block, b);
            bl = bl->next;
        }
        if (b->critical)
        {
            b->critical = false;
            blockArray[b->blocknum] = 0;
        }
        if (b->head != b->tail && b->head->fwd != b->tail)
        {
            QUAD* p = b->head->fwd;
            QUAD* q = b->tail->fwd;
            while (q != p)
            {
                if (p->dc.opcode != i_dbgblock && p->dc.opcode != i_dbgblockend && p->dc.opcode != i_var &&
                    p->dc.opcode != i_func && p->dc.opcode != i_label)
                {
                    RemoveInstruction(p);
                }
                p = p->fwd;
            }
        }
    }
}
static void unlinkBlock(Block* succ, Block* pred)
{
    BLOCKLIST** bl = &succ->pred;
    while (*bl && (*bl)->block != pred)
        bl = &(*bl)->next;
    if (*bl)
    {
        *bl = (*bl)->next;
        removeDeadBlock(succ);
    }
}
// active mark = 0 to not have to initialize large sets
static void removeMark(std::unordered_set<int>& bls, Block* b)
{
    BLOCKLIST* bl;
    if (b->blocknum == exitBlock || b->temp)
        return;
    b->temp = true;
    bls.insert(b->blocknum);
    bl = b->succ;
    while (bl)
    {
        removeMark(bls, bl->block);
        bl = bl->next;
    }
}
void reflowConditional(Block* src, Block* dst)
{
    BLOCKLIST *bl, *bl1 = src->succ;
    BLOCKLIST temp;
    std::unordered_set<int> bls;
    int i;
    temp.block = dst;
    temp.next = nullptr;
    src->succ = &temp;
    for (i = 0; i < blockCount; i++)
        if (blockArray[i])
            blockArray[i]->temp = false;
    removeMark(bls, blockArray[0]);
    for (i = 1; i < blockCount; i++)
        if (blockArray[i] && blockArray[i]->alwayslive)
            removeMark(bls, blockArray[i]);
    src->succ = bl1;
    for (i = 0; i < blockCount; i++)
        if (blockArray[i])
            blockArray[i]->temp = false;
    bl = bl1;
    while (bl)
    {
        if (bl->block != dst)
            removeDeadBlocks(bls, src, bl->block);
        bl = bl->next;
    }
    if (dst->critical)
    {
        Block* crit = dst;
        BLOCKLIST* bl = crit->succ->block->pred;
        while (bl)
        {
            if (bl->block == crit)
            {
                bl->block = src;
                break;
            }
            bl = bl->next;
        }
        dst = crit->succ->block;
        crit->succ = crit->pred = nullptr;
        blockArray[crit->blocknum] = nullptr;
    }
    // it may have died in the above code..
    if (!src->dead)
    {
        src->succ->block = dst;
        src->succ->next = nullptr;
    }
}
}  // namespace Optimizer
