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
#include "memory.h"
#include "ilive.h"
#include "idefines.h"
#include "iflowgraph.h"
#include "ideadblock.h"
#include "iloop.h"
#include "ildata.h"
#include <algorithm>
#include <functional>
namespace Optimizer
{

/* Lengauer-tarjan method for computing the dominator tree */
/* this implementation based on a paper by Martin Richards */
static int domCount;

/* this algorithm could be implemented more efficiently with individual arrays
 * than with a structure like this, but, for now we'll take a minor penalty
 * for structured coding
 */
struct TarJan
{
    int blocknum;
    int parent;
    BLOCKLIST *preds, *succs;
    int semi;
    int idom;
    int ancestor;
    int best;
    std::unordered_set<int> bucket;
};

#define DomLink(v, w) vectorData[w].ancestor = (v)

#ifdef SLOW
static int domEval(std::vector<TarJan>& vectorData, int v)
{
    int a = vectorData[v]->ancestor;
    while (vectorData[a]->ancestor)
    {
        if (vectorData[v].semi > vectorData[a].semi)
            v = a;
        a = vectorData[a]->ancestor;
    }
    /* v now is vertex with smallest semidominator */
    return v;
}
#else
static void domCompress(std::vector<TarJan>& vectorData, int v)
{
    int a = vectorData[v].ancestor;
    if (vectorData[a].ancestor)
    {
        domCompress(vectorData, a);
        if (vectorData[vectorData[v].best].semi > vectorData[vectorData[a].best].semi)
            vectorData[v].best = vectorData[a].best;
        vectorData[v].ancestor = vectorData[a].ancestor;
    }
}
static int domEval(std::vector<TarJan>& vectorData, int v)
{
    if (!vectorData[v].ancestor)
        return v;
    domCompress(vectorData, v);
    return vectorData[v].best;
}
#endif
static void PostDominators(void)
{
    int w, i;
    domCount = 0;
    for (i = 0; i < blockCount; i++)
        if (blockArray[i])
            blockArray[i]->dfstOrder = 0;
    WalkFlowgraph(blockArray[exitBlock], false, [](enum e_fgtype type, Block* parent, Block* b) {
        if (type == F_TREE)
        {
            b->dfstOrder = ++domCount;
        }
        return true;
    });
    std::vector<TarJan> vectorData(domCount + 1);
    WalkFlowgraph(blockArray[exitBlock], false, [&vectorData](enum e_fgtype type, Block* parent, Block* b) {
        if (type == F_TREE && parent != nullptr)
        {
            TarJan& t = vectorData[b->dfstOrder];
            t.blocknum = b->blocknum;
            t.parent = parent->dfstOrder;
            t.succs = b->succ;
            t.preds = b->pred;
            t.semi = b->dfstOrder;
            t.idom = 0;
            t.ancestor = 0;
            t.best = b->dfstOrder;
        }
        return true;
    });

    for (w = domCount; w >= 2; w--)
    {
        int p = vectorData[w].parent;
        TarJan& v = vectorData[w];
        BLOCKLIST* bl = v.succs;
        while (bl)
        {
            int u = domEval(vectorData, bl->block->dfstOrder);
            if (vectorData[w].semi > vectorData[u].semi)
                vectorData[w].semi = vectorData[u].semi;
            bl = bl->next;
        }
        vectorData[vectorData[w].semi].bucket.insert(w);
        DomLink(p, w);
        for (auto v : vectorData[p].bucket)
        {
            int u = domEval(vectorData, v);
            if (vectorData[u].semi >= p)
                vectorData[v].idom = p;
            else
                vectorData[v].idom = u;
        }
        vectorData[p].bucket.clear();
    }
    for (w = 2; w <= domCount; w++)
    {
        if (vectorData[w].idom != vectorData[w].semi)
        {
            vectorData[w].idom = vectorData[vectorData[w].idom].idom;
        }
        /* transfer idom to our block struct */
        blockArray[vectorData[w].blocknum]->pdom = vectorData[vectorData[w].idom].blocknum;
    }
}
static void Dominators(void)
{
    int w, i;
    domCount = 0;
    for (i = 0; i < blockCount; i++)
        if (blockArray[i])
            blockArray[i]->dfstOrder = 0;
    WalkFlowgraph(blockArray[0], true, [](enum e_fgtype type, Block* parent, Block* b) {
        if (type == F_TREE)
        {
            b->dfstOrder = ++domCount;
        }
        return true;
    });
    std::vector<TarJan> vectorData(domCount + 1);
    WalkFlowgraph(blockArray[0], true, [&vectorData](enum e_fgtype type, Block* parent, Block* b) {
        if (type == F_TREE && parent != nullptr)
        {
            TarJan& t = vectorData[b->dfstOrder];
            t.blocknum = b->blocknum;
            t.parent = parent->dfstOrder;
            t.succs = b->succ;
            t.preds = b->pred;
            t.semi = b->dfstOrder;
            t.idom = 0;
            t.ancestor = 0;
            t.best = b->dfstOrder;
        }
        return true;
    });

    for (w = domCount; w >= 2; w--)
    {
        int p = vectorData[w].parent;
        TarJan& v = vectorData[w];
        BLOCKLIST* bl = v.preds;
        while (bl)
        {
            int u = domEval(vectorData, bl->block->dfstOrder);
            if (vectorData[w].semi > vectorData[u].semi)
                vectorData[w].semi = vectorData[u].semi;
            bl = bl->next;
        }
        vectorData[vectorData[w].semi].bucket.insert(w);
        DomLink(p, w);
        for (auto v : vectorData[p].bucket)
        {
            int u = domEval(vectorData, v);
            if (vectorData[u].semi >= p)
                vectorData[v].idom = p;
            else
                vectorData[v].idom = u;
        }
        vectorData[p].bucket.clear();
    }
    for (w = 2; w <= domCount; w++)
    {
        if (vectorData[w].idom != vectorData[w].semi)
        {
            vectorData[w].idom = vectorData[vectorData[w].idom].idom;
        }
        /* transfer idom to our block struct */
        blockArray[vectorData[w].blocknum]->idom = vectorData[vectorData[w].idom].blocknum;
    }
    /* now make the forward tree */
    for (i = blockCount - 1; i >= 1; i--)
    {
        /* make dominates lists by walking the idom tree backwards from each node*/
        if (blockArray[i] && blockArray[i]->pred)
        {
            int w = blockArray[i]->idom;
            Block* ub = blockArray[w];
            BLOCKLIST* bl = oAllocate<BLOCKLIST>();
            bl->block = blockArray[i];
            bl->next = ub->dominates;
            ub->dominates = bl;
        }
    }
}
bool dominatedby(Block* src, Block* ancestor)
{
    int idom = src->idom;
    while (idom > 0)
    {
        if (idom == ancestor->blocknum)
            return true;
        idom = blockArray[idom]->idom;
    }
    return false;
}
/* we are also calculating the reverse postorder here
 * it will be needed later for the loop handling
 */
static void DominanceFrontier(Block* b, int* count)
{
    BLOCKLIST *c = b->dominates, *s;
    while (c)
    {
        DominanceFrontier(c->block, count);
        c = c->next;
    }
    b->reversePostOrder = (*count)++;
    s = b->succ;
    while (s)
    {
        if (s->block->idom != b->blocknum)
        {
            BLOCKLIST* t = oAllocate<BLOCKLIST>();
            t->next = b->dominanceFrontier;
            t->block = s->block;
            b->dominanceFrontier = t;
        }
        s = s->next;
    }
    c = b->dominates;
    while (c)
    {
        BLOCKLIST* bl = c->block->dominanceFrontier;
        while (bl)
        {
            if (!dominatedby(bl->block, b))
            {
                BLOCKLIST* t = oAllocate<BLOCKLIST>();
                t->next = b->dominanceFrontier;
                t->block = bl->block;
                b->dominanceFrontier = t;
            }
            bl = bl->next;
        }
        c = c->next;
    }
}
void doms_only(bool always)
{
    int dfsCount = 0;
    int i;
    int n = blockCount;
    (void)always;
    if (always)
    {
        criticalThunks = nullptr;
        criticalThunkPtr = &criticalThunks;
    }
    WalkFlowgraph(blockArray[0], true, RemoveCriticalEdges);
    if (blockCount != n)
    {
        QUAD* head = intermed_head;
        blockArray.clear();
        blockArray.resize(blockCount + 1000);
        while (head)
        {
            if (head->dc.opcode == i_block)
            {
                blockArray[head->dc.v.label] = head->block;
            }
            head = head->fwd;
        }
        head = criticalThunks;
        while (head)
        {
            if (head->dc.opcode == i_block)
            {
                blockArray[head->dc.v.label] = head->block;
            }
            head = head->fwd;
        }
        *criticalThunkPtr = Allocate<QUAD>();
        (*criticalThunkPtr)->dc.opcode = i_label;
        (*criticalThunkPtr)->dc.v.label = -1;
        criticalThunkPtr = (QUAD**)*criticalThunkPtr;
    }
    CancelInfinite(blockCount);
    blockArray[0]->dominates = nullptr;
    for (i = 1; i < blockCount; i++)
    {
        if (blockArray[i])
        {
            removeDeadBlock(blockArray[i]);
            if (blockArray[i])
            {
                blockArray[i]->idom = 0;
                blockArray[i]->dominates = nullptr;
            }
        }
    }
    Dominators();
    PostDominators();
    for (i = 0; i < blockCount; i++)
    {
        if (blockArray[i])
        {
            blockArray[i]->visiteddfst = blockArray[i]->pred != nullptr;
            blockArray[i]->dominanceFrontier = nullptr;
        }
    }
    DominanceFrontier(blockArray[0], &dfsCount);
    CalculateEdges(blockArray[0]);
    BuildLoopTree();
}
}  // namespace Optimizer
