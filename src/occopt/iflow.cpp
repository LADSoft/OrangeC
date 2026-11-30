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
#include "ioptimizer.h"
#include "beinterfdefs.h"
#include "iflow.h"
#include "config.h"
#include "iblock.h"
#include "ildata.h"
#include "memory.h"
#include "ilocal.h"
#include "iflow.h"
#include "iloop.h"
#include "ilive.h"
#include <algorithm>
#include <functional>
#include "optmain.h"
#include "iflowgraph.h"
#include "ideadblock.h"
#include "idom.h"
namespace Optimizer
{
void flow_init(void) {}
/* dump the flow graph */

void dump_flowgraph(void)
{
    int i;
    for (i = 0; i < blockCount; i++)
    {
        Block* b = blockArray[i];
        BLOCKLIST* list1 = b->pred;
        int i;
        fprintf(icdFile, "\n; %d: ", b->blocknum + 1);
        while (list1)
        {
            fprintf(icdFile, " %d", list1->block->blocknum + 1);
            list1 = list1->next;
        }
        fprintf(icdFile, " *");
        list1 = b->succ;
        while (list1)
        {
            fprintf(icdFile, " %d", list1->block->blocknum + 1);
            list1 = list1->next;
        }

        fprintf(icdFile, "\n\t : %d /", b->idom + 1);
        list1 = b->dominates;
        while (list1)
        {
            fprintf(icdFile, " %d", list1->block->blocknum + 1);
            list1 = list1->next;
        }

        fprintf(icdFile, "\n\t $");
        list1 = b->dominanceFrontier;
        while (list1)
        {
            fprintf(icdFile, " %d", list1->block->blocknum + 1);
            list1 = list1->next;
        }
    }
    fprintf(icdFile, "\n");
}
static void RemoveDuplicateGotos(void)
{
    QUAD* head = intermed_head;
    while (head)
    {
        if (head->dc.opcode == i_goto)
        {
            while (head->fwd && head->fwd->dc.opcode == i_goto)
                RemoveInstruction(head->fwd);
        }
        head = head->fwd;
    }
}
static void basicFlowInfo(std::map<int, Block*>& labels)
{
    QUAD *head = intermed_head, *block;
    int low = INT_MAX, high = 0;
    blockArray.clear();
    blockArray.resize(blockCount + 1000);
    while (head)
    {
        criticalThunks = intermed_head;
        if (head->dc.opcode == i_block)
        {
            if (!head->block->dead)
                blockArray[head->dc.v.label] = head->block;
        }
        if (head->dc.opcode == i_label)
        {
            if (head->dc.v.label < low)
                low = head->dc.v.label;
            if (head->dc.v.label >= high)
                high = head->dc.v.label + 1;
        }
        head = head->fwd;
    }
    head = intermed_head;
    block = head;
    while (head)
    {
        if (head->dc.opcode == i_block)
        {
            block = head;
        }
        if (head->dc.opcode == i_label)
        {
            if (computedLabels.find(head->dc.v.label) != computedLabels.end())
                block->moveBarrier = true;
            labels[head->dc.v.label] = block->block; /* the block num*/
        }
        head = head->fwd;
    }
}
/* find a label on the list */

/* insert on a flowgraph node */
static void flowinsert(BLOCKLIST** pos, Block* valuesource)
{
    BLOCKLIST* nblock = oAllocate<BLOCKLIST>();
    nblock->next = (*pos);
    (*pos) = nblock;
    nblock->block = valuesource;
}
/* create the flowgraph.  */
static void gather_flowgraph(std::map<int, Block*>& labels)
{
    Block* temp;
    int i;
    for (i = 0; i < blockCount; i++)
    {
        Block* b = blockArray[i];
        if (!b->dead)
        {
            QUAD* tail = b->tail;
            while (tail->ignoreMe)
                tail = tail->back;
            switch (tail->dc.opcode)
            {
                case i_goto:
                case i_asmgoto:
                    temp = labels[tail->dc.v.label];
                    if (temp)
                    {
                        flowinsert(&temp->pred, b);
                        flowinsert(&b->succ, temp);
                    }
                    else
                    {
                        diag("flow:unfound label");
                        /*                    printf("g %d", tail->dc.v.label); */
                    }
                    break;
                case i_computedgoto:
                    for (auto v : computedLabels)
                    {
                        temp = labels[v];
                        if (temp)
                        {
                            flowinsert(&temp->pred, b);
                            flowinsert(&b->succ, temp);
                        }
                    }
                    break;
                case i_swbranch:
                    while (tail->dc.opcode == i_swbranch)
                    {
                        temp = labels[tail->dc.v.label];
                        if (temp)
                        {
                            flowinsert(&temp->pred, b);
                            flowinsert(&b->succ, temp);
                        }
                        else
                        {
                            diag("flow:unfound label");
                            /*                        printf("dc %d", tail->dc.v.label); */
                        }
                        tail = tail->back;
                    }
                    // fallthrough
                case i_coswitch:
                    temp = labels[tail->dc.v.label];
                    if (temp)
                    {
                        flowinsert(&temp->pred, b);
                        flowinsert(&b->succ, temp);
                    }
                    else
                    {
                        diag("flow:unfound label");
                        /*                    printf("cs %d", tail->dc.v.label); */
                    }
                    break;
                case i_asmcond:
                case i_je:
                case i_jne:
                case i_jl:
                case i_jc:
                case i_jg:
                case i_ja:
                case i_jle:
                case i_jbe:
                case i_jge:
                case i_jnc:
                case i_jbitne:
                case i_jbite:
                case i_cmpblock:
                    temp = labels[tail->dc.v.label];
                    if (temp)
                    {
                        flowinsert(&temp->pred, b);
                        flowinsert(&b->succ, temp);
                    }
                    else
                    {
                        diag("flow:unfound label");
                        /*                    printf("j %d", tail->dc.v.label); */
                    }
                    /* fall through */
                default:
                    if (i != blockCount - 1)
                    {
                        Block* temp = blockArray[i + 1];
                        flowinsert(&temp->pred, b);
                        flowinsert(&b->succ, temp);
                    }
                    break;
            }
        }
    }
    // associate live blocks without a predecessor with blockarray[0]
    for (i = 0; i < blockCount; i++)
    {
        Block* b = blockArray[i];
        if (b->alwayslive && !b->pred)
        {
            Block* temp = blockArray[0];
            flowinsert(&temp->succ, b);
            flowinsert(&b->pred, temp);
        }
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
/* main routine for creating flowgraph and dominator info */
void flows_and_doms(void)
{
    BLOCKLIST* bl;
    int i;
    if (exitBlock == 0)
    {
        exitBlock = blockCount - 1;
        //        currentBlock->tail = intermed_tail;
    }
    else
    {
        int i;
        for (i = 0; i < blockCount; i++)
        {
            blockArray[i]->succ = blockArray[i]->pred = nullptr;
        }
    }

    RemoveDuplicateGotos();
    std::map<int, Block*> labels;
    basicFlowInfo(labels);
    gather_flowgraph(labels);
    doms_only(true);
    if (icdFile)
    {
        fprintf(icdFile, "; Flowgraph dump");
        dump_flowgraph();
    }
}
}  // namespace Optimizer
