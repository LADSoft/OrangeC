/* Software License Agreement
 *
 *     Copyright(C) 1994-2026 David Lindauer, (LADSoft)
 *
 *     This file is part of the Orange C Compiler package.
 *
 *     The Orange C Compiler package is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.s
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
#include <map>
#include "beinterfdefs.h"
#include "iblock.h"
#include "memory.h"
#include "ilive.h"
#include "iflowgraph.h"
#include "idefines.h"
#include "itemp.h"
#include <algorithm>
#include <functional>
#include "my_sprintf.h"
#include "ildata.h"

namespace Optimizer
{
static std::map<long long, std::map<int, IMODE*>> immediate_cache;
static std::unordered_map<long long, e_fgtype> edgeHash;
std::vector<std::list<int>> flowPred, flowSucc;
QUAD *criticalThunks, **criticalThunkPtr;
int walkPreorder, walkPostorder;

void flowInit()
{
    immediate_cache.clear();
    edgeHash.clear();
}
SimpleExpression* anonymousVar(enum e_scc_type storage_class, SimpleType* tp)
{
    static int anonct = 1;
    char buf[256];
    SimpleSymbol* rv = Allocate<SimpleSymbol>();
    //    rv->key = NextSymbolKey();
    if (tp->size == 0 && (tp->type == st_struct || tp->type == st_union))
        tp = tp->sp->tp;
    rv->storage_class = storage_class;
    rv->tp = tp;
    rv->anonymous = true;
    rv->allocate = true;
    if (currentFunction)
        rv->i = currentFunction->i;
    my_sprintf(buf, "$anontempSE%d", anonct++);
    rv->name = rv->outputName = litlate(buf);
    rv->align = tp->sp && tp->sp->align ? tp->sp->align : alignFromISZ(tp->sizeFromType);
    cacheTempSymbol(rv);
    SimpleExpression* rve = Allocate<SimpleExpression>();
    rve->type = storage_class == scc_auto || storage_class == scc_parameter ? se_auto : se_global;
    rve->sp = rv;
    return rve;
}

Optimizer::IMODE* make_immed(int size, long long i)
/*
 *      make a node to reference an immediate value i.
 */

{
    // i tried using multimap here, but, MSVC and OCC have problems using long long as a multimap index...
    // g++ and clang (and apparently older versiosn of msvc) get it right but it confuses the builds to have differences in this
    // behavior...
    auto ap = immediate_cache[i][size];
    if (ap)
    {
        return ap;
    }
    ap = Allocate<Optimizer::IMODE>();
    ap->mode = i_immed;
    ap->offset = Allocate<Optimizer::SimpleExpression>();
    ap->offset->type = Optimizer::se_i;
    ap->offset->i = i;
    ap->size = size;
    immediate_cache[i][size] = ap;
    return ap;
}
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

bool CompareTypes(Optimizer::SimpleType* typ1, Optimizer::SimpleType* typ2, int exact)
{
    if (typ1->type == st_any || typ2->type == st_any)
        return true;
    while (typ1->type == st_rref || typ1->type == st_lref)
        typ1 = typ1->btp;
    while (typ2->type == st_rref || typ2->type == st_lref)
        typ2 = typ2->btp;
    if (typ1->type == st_pointer && typ2->type == st_pointer)
    {
        if (exact)
        {
            int arr = false;
            while (typ1->type == st_pointer && typ2->type == st_pointer)
            {
                if (typ1->msil != typ2->msil)
                    return false;
                if (arr && (typ1->isarray != typ2->isarray))
                    return false;
                if (arr && typ1->size != typ2->size)
                    return false;
                arr |= typ1->isarray | typ2->isarray;
                typ1 = typ1->btp;
                typ2 = typ2->btp;
            }
            return CompareTypes(typ1, typ2, true);
        }

        else
            return true;
    }
    if (exact && (typ1->type == st_func || (typ1->type == st_pointer && typ1->btp->type == st_func)) &&
        (typ2->type == st_func || (typ2->type == st_pointer && typ2->btp->type == st_func)))
    {

        if (typ1->type == st_pointer)
            typ1 = typ1->btp;
        if (typ2->type == st_pointer)
            typ2 = typ2->btp;
        if (!CompareTypes(typ1->btp, typ2->btp, exact))
            return false;
        if (!!typ1->sp != !!typ2->sp)
            return false;
        if (typ1->sp)
        {
            LIST* l1 = typ1->sp->syms;
            LIST* l2 = typ2->sp->syms;
            while (l1 && l2)
            {
                Optimizer::SimpleSymbol* s1 = (Optimizer::SimpleSymbol*)l1->data;
                Optimizer::SimpleSymbol* s2 = (Optimizer::SimpleSymbol*)l2->data;
                if (!CompareTypes(s1->tp, s2->tp, exact))
                    return false;
            }

            return !l1 && !l2;
        }
        return true;
    }
    if (cparams.prm_cplusplus)
    {
        if (typ1->scoped != typ2->scoped)
            return false;
        if (typ1->type == st_enum)
        {
            if (typ2->type == st_enum)
                return typ1->sp == typ2->sp;
            else
                return (typ2->type == st_i || typ2->type == st_ui);
        }
        else if (typ2->type == st_enum)
        {
            return (typ1->type == st_i || typ1->type == st_ui);
        }
        if (typ1->type == typ2->type && typ1->type == st_memberptr)
        {
            if (typ1->sp != typ2->sp)
            {
                //                if (classRefCount(typ1->sp, typ2->sp) != 1)
                return false;
            }
            return CompareTypes(typ1->btp, typ2->btp, exact);
        }
    }
    if (typ1->type == typ2->type && typ1->type == st___string)
        return true;
    if (typ1->type == st___object)  // object matches anything
        return true;
    if (typ1->type == typ2->type && (typ1->type == st_struct || typ1->type == st_union || (exact && typ1->type == st_enum)))
        return typ1->sp == typ2->sp;
    if (typ1->type == typ2->type || (!exact && typ2->type < st_void && typ1->type < st_void))
        return true;
    if (typ1->type == st_func && typ2->type == st_func)
        return true;
    else if (!exact && ((typ1->type == st_pointer && ((typ2->type == st_pointer && typ2->btp->type == st_func) ||
                                                      typ2->type == st_func || typ2->type == st_i || typ2->type == st_ui)) ||
                        (typ2->type == st_pointer && ((typ1->type == st_pointer && typ1->btp->type == st_func) ||
                                                      typ1->type == st_func || typ1->type == st_i || typ1->type == st_ui))))
        return (true);
    else if (typ1->type == st_enum && (typ2->type == st_i || typ2->type == st_ui))
    {
        return true;
    }
    else if (typ2->type == st_enum && (typ1->type == st_i || typ1->type == st_ui))
    {
        return true;
    }
    return false;
}
bool equalnode(Optimizer::SimpleExpression* left, Optimizer::SimpleExpression* right)
{
    if (left->type != right->type)
        return false;
    switch (left->type)
    {
        case Optimizer::se_msil_array_init:
            return CompareTypes(left->tp, right->tp, true);
        case Optimizer::se_uminus:
            return equalnode(left->left, right->left);
        case Optimizer::se_add:
        case Optimizer::se_sub:
            return equalnode(left->left, right->left) && equalnode(left->right, right->right);  // this is naive but...
        case Optimizer::se_i:
        case Optimizer::se_labcon:
            return left->i == right->i;
        case Optimizer::se_f:
        case Optimizer::se_fi:
            return left->f == right->f;
        case Optimizer::se_fc:
            return left->c.i == right->c.i && left->c.r == right->c.r;
        default:
            return left->sp == right->sp;
    }
}

int equalimode(Optimizer::IMODE* ap1, Optimizer::IMODE* ap2)
/*
 * return true if the imodes match
 */
{
    if (!ap1 || !ap2)
        return false;
    if (ap1->mode && ap1->mode != ap2->mode)
        return false;
    if (ap1->retval || ap2->retval)
        return false;
    /*   if (ap1->size && ap1->size != ap2->size)*/
    /*      return false;*/
    switch (ap1->mode)
    {

        case i_none:
            return false;
        default:
            if (ap1->offset->isvolatile || ap2->offset->isvolatile)
                return false;
            return equalnode(ap1->offset, ap2->offset);
    }
}

void FGWalker(std::function<int(enum e_fgtype type, Block* parent, Block* b)> func, Block* cur, int fwd)
{
    BLOCKLIST* l;
    if (fwd)
        l = cur->succ;
    else
        l = cur->pred;
    cur->preWalk = walkPreorder++;
    while (l)
    {
        if (l->block->preWalk == 0)
        {
            /* tree*/
            if (func(F_TREE, cur, l->block))
                FGWalker(func, l->block, fwd);
        }
        else if (l->block->postWalk == 0)
        {
            /* back edge*/
            func(F_BACKEDGE, cur, l->block);
        }
        else if (l->block->preWalk > cur->preWalk)
        {
            /* forward edge*/
            func(F_FORWARDEDGE, cur, l->block);
        }
        else
        {
            /* cross edge*/
            func(F_CROSSEDGE, cur, l->block);
        }
        l = l->next;
    }
    cur->postWalk = walkPostorder++;
}
/* depth first search entry point */
void WalkFlowgraph(Block* b, int fwd, std::function<int(enum e_fgtype type, Block* parent, Block* b)> func)
{
    int i;
    walkPreorder = 1;
    walkPostorder = 1;

    for (i = 0; i < blockCount; i++)
        if (blockArray[i])
            blockArray[i]->preWalk = blockArray[i]->postWalk = 0;

    if (func(F_TREE, nullptr, b))
        FGWalker(std::move(func), b, fwd);
}
// have to do this to make the rtti happy in the face of infinite blocks
void MoveLabelsToExit(Block* b)
{
    QUAD* head = b->head;
    while (head && head != b->tail)
    {
        QUAD* next = head->fwd;
        if (head->dc.opcode == i_label)
        {
            QUAD* q = blockArray[exitBlock]->head;
            head->fwd->back = head->back;
            head->back->fwd = head->fwd;
            q->fwd->back = head;
            head->fwd = q->fwd;
            q->fwd = head;
            head->back = q;
        }
        head = next;
    }
}
/* not even thinking about assert() or longjmp() */
int RemoveCriticalEdges(enum e_fgtype type, Block* parent, Block* in)
{
    (void)parent;
    if (type == F_TREE)
    {
        BLOCKLIST* f = in->succ;
        if (f && f->next && !f->block->head->moveBarrier)
        {
            while (f)
            {
                BLOCKLIST* b = f->block->pred;
                if (b && b->next && !b->block->head->moveBarrier)
                {
                    /* critical edge, we need to insert something... */
                    /* we won't need to revist this so we don't care what
                     * it does to the presetn tree walk
                     */
                    BLOCKLIST* m = oAllocate<BLOCKLIST>();
                    m->block = NewBlock();
                    BLOCKLIST* q;

                    QUAD *quad, *quad2;

                    m->block->critical = true;

                    /* note : the following does NOT insert jmps for the
                     * newly added block
                     */
                    *criticalThunkPtr = quad = Allocate<QUAD>();
                    criticalThunkPtr = &quad->fwd;
                    quad->dc.opcode = i_block;
                    quad->block = m->block;
                    quad->dc.v.label = m->block->blocknum;

                    *criticalThunkPtr = quad2 = Allocate<QUAD>();
                    criticalThunkPtr = &quad2->fwd;
                    quad2->back = quad;
                    quad2->dc.opcode = i_blockend;
                    quad2->block = m->block;
                    //					quad2->dc.v.label = m->block->blocknum;

                    m->block->head = quad;
                    m->block->tail = quad2;

                    q = oAllocate<BLOCKLIST>();
                    q->block = in;
                    m->block->pred = q;
                    q = oAllocate<BLOCKLIST>();
                    q->block = f->block;
                    m->block->succ = q;

                    f->block = m->block;
                    q = b;
                    while (q)
                    {
                        if (q->block->blocknum == in->blocknum)
                        {
                            q->block = m->block;
                            break;
                        }
                        q = q->next;
                    }
                }
                f = f->next;
            }
        }
    }
    return true;
}
void InsertLabel(Block* b, int label)
{
    // insert a label in the target block
    QUAD* head = b->head;
    QUAD* lbl = Allocate<QUAD>();
    lbl->dc.opcode = i_label;
    lbl->dc.v.label = label;
    while (head->ignoreMe || head->dc.opcode == i_block)
        head = head->fwd;
    lbl->back = head->back;
    lbl->fwd = head;
    if (head->back == b->tail)
    {
        b->tail = lbl;
    }
    head->back = head->back->fwd = lbl;
    lbl->block = b;
}
void MoveBlockTo(Block* b)
{
    Block* prev = b->pred->block;
    Block* succ = b->succ->block;
    QUAD* head;
    QUAD* tail = prev->tail;
    QUAD* jmp = Allocate<QUAD>();
    QUAD* insert = b->tail;
    int label = nextLabel++;
    if (b->tail->dc.opcode == i_blockend)
        RemoveInstruction(b->tail);
    // insert a jump at the end of the block
    jmp->dc.opcode = i_goto;
    jmp->block = b;
    jmp->dc.v.label = label;
    jmp->fwd = b->tail->fwd;
    jmp->back = b->tail;
    if (jmp->fwd)
        jmp->fwd->back = jmp;
    jmp->back->fwd = jmp;
    b->tail = jmp;

    InsertLabel(succ, label);

    // unlink
    if (b->head == criticalThunks)
        criticalThunks = b->tail->fwd;
    if (b->head->back)
        b->head->back->fwd = b->tail->fwd;
    if (b->tail->fwd)
        b->tail->fwd->back = b->head->back;

    // relink
    prev->tail->fwd->back = b->tail;
    b->tail->fwd = prev->tail->fwd;
    prev->tail->fwd = b->head;
    b->head->back = prev->tail;
}
void SwapBranchSense(QUAD* jmp)
{
    Block* b = jmp->block;
    BLOCKLIST* f = b->succ;
    BLOCKLIST* s = f->next;
    s->next = f;
    f->next = nullptr;
    b->succ = s;
    switch (jmp->dc.opcode)
    {
        case i_jbite:
            jmp->dc.opcode = i_jbitne;
            break;
        case i_jbitne:
            jmp->dc.opcode = i_jbite;
            break;
        case i_je:
            jmp->dc.opcode = i_jne;
            break;
        case i_jne:
            jmp->dc.opcode = i_je;
            break;
        case i_jl:
            jmp->dc.opcode = i_jge;
            break;
        case i_jc:
            jmp->dc.opcode = i_jnc;
            break;
        case i_jg:
            jmp->dc.opcode = i_jle;
            break;
        case i_ja:
            jmp->dc.opcode = i_jbe;
            break;
        case i_jle:
            jmp->dc.opcode = i_jg;
            break;
        case i_jbe:
            jmp->dc.opcode = i_ja;
            break;
        case i_jge:
            jmp->dc.opcode = i_jl;
            break;
        case i_jnc:
            jmp->dc.opcode = i_jc;
            break;
        default:
            diag("SwapBranchSense: non-branch");
            break;
    }
}
void UnlinkCritical(Block* s)
{
    BLOCKLIST* bl;
    s->critical = false;
    s->dead = true;
    blockArray[s->blocknum] = nullptr;
    bl = s->pred->block->succ;
    while (bl)
    {
        if (bl->block == s)
        {
            bl->block = s->succ->block;
            break;
        }
        bl = bl->next;
    }
    bl = s->succ->block->pred;
    while (bl)
    {
        if (bl->block == s)
        {
            bl->block = s->pred->block;
            break;
        }
        bl = bl->next;
    }
}
void RemoveCriticalThunks(void)
{
    int i;
    for (i = 0; i < blockCount; i++)
    {
        Block* b = blockArray[i];
        if (b && i != exitBlock && !b->critical && !b->dead)
        {
            QUAD* bjmp = beforeJmp(b->tail, false);
            if (bjmp->dc.opcode == i_coswitch || bjmp->dc.opcode == i_computedgoto)
            {

                QUAD* i = bjmp;
                BLOCKLIST* sl = b->succ;
                while (sl)
                {
                    Block* s = sl->block;
                    if (s->critical)
                    {
                        s->critical = false;
                        if (s->head->fwd != s->tail)
                        {
                            int lbl = nextLabel++;
                            MoveBlockTo(s);
                            InsertLabel(s, lbl);
                            i->dc.v.label = lbl;
                        }
                        else
                        {
                            UnlinkCritical(s);
                        }
                    }
                    i = i->fwd;
                    sl = sl->next;
                }
            }
            else if ((bjmp->dc.opcode >= i_jbitne && bjmp->dc.opcode <= i_jge) || bjmp->dc.opcode == i_cmpblock)
            {
                Block* s = b->succ->block;
                Block* n = b->succ->next->block;
                if (s->critical)
                {
                    s->critical = false;
                    if (s->head->fwd != s->tail)
                    {
                        MoveBlockTo(s);
                        if (n->critical)
                        {
                            n->critical = false;
                            if (n->head->fwd != n->tail)
                            {
                                int lbl = nextLabel++;
                                InsertLabel(b->succ->block, lbl);
                                bjmp->dc.v.label = lbl;
                                SwapBranchSense(bjmp);
                                MoveBlockTo(n);
                            }
                            else
                            {
                                UnlinkCritical(n);
                            }
                        }
                    }
                    else
                    {
                        UnlinkCritical(s);
                        if (n->critical)
                        {
                            n->critical = false;
                            if (n->head->fwd != n->tail)
                            {
                                int lbl = nextLabel++;
                                bjmp->dc.v.label = lbl;
                                InsertLabel(b->succ->block, lbl);
                                SwapBranchSense(bjmp);
                                MoveBlockTo(n);
                            }
                            else
                            {
                                UnlinkCritical(n);
                            }
                        }
                    }
                }
                else if (n->critical)
                {
                    n->critical = false;
                    if (n->head->fwd != n->tail)
                    {
                        int lbl = nextLabel++;
                        bjmp->dc.v.label = lbl;
                        InsertLabel(b->succ->block, lbl);
                        SwapBranchSense(bjmp);
                        MoveBlockTo(n);
                    }
                    else
                    {
                        UnlinkCritical(n);
                    }
                }
            }
            else if (b->succ->block->critical)
            {
                Block* s = b->succ->block;
                s->critical = false;
                if (b->succ->next)
                    diag("RemoveCritical - invalid flow");
                if (s->head->fwd != s->tail)
                {
                    MoveBlockTo(s);
                    if (bjmp->dc.opcode == i_goto)
                    {
                        RemoveInstruction(bjmp);
                    }
                }
                else
                {
                    UnlinkCritical(s);
                }
            }
        }
    }
}
Optimizer::SimpleSymbol* varsp(Optimizer::SimpleExpression* node)
{
    if (!node)
        return 0;
    switch (node->type)
    {
        case Optimizer::se_auto:
        case Optimizer::se_pc:
        case Optimizer::se_global:
        case Optimizer::se_tempref:
        case Optimizer::se_threadlocal:
            return node->sp;
        default:
            return 0;
    }
}
static long long hashfunc(unsigned i, unsigned j) { return (((long long)i) << 24) | j; }
void CalculateEdges(Block* b)
{
    edgeHash.clear();
    WalkFlowgraph(b, true, [](enum e_fgtype type, Block* parent, Block* in) {
        if (parent)
        {
            long long bucket = hashfunc(parent->blocknum, in->blocknum);
            edgeHash[bucket] = type;
        }
        return true;
    });
}
enum e_fgtype getEdgeType(int first, int second)
{
    long long bucket = hashfunc(first, second);
    auto it = edgeHash.find(bucket);
    if (it != edgeHash.end())
        return it->second;
    return F_NONE;
}
bool matchesop(enum i_ops one, enum i_ops two)
{
    if (one == two)
        return true;
    switch (one)
    {
        case i_neg:
            return two == i_add || two == i_sub || two == i_mul;
        case i_not:
        case i_add:
        case i_sub:
            return two == i_add || two == i_sub;
        case i_mul:
        case i_lsl:
            return two == i_mul || two == i_lsl;
        default:
            return false;
    }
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
        if (b && !b->dead)
        {
            QUAD* tail = b->tail;
            while (tail->ignoreMe || tail->dc.opcode == i_blockend)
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
                default: {
                    auto head = tail->fwd;
                    while (head && head->dc.opcode != i_block)
                        head = head->fwd;
                    if (head)
                    {
                        Block* temp = head->block;
                        flowinsert(&temp->pred, b);
                        flowinsert(&b->succ, temp);
                    }
                }
                break;
            }
        }
    }
    // associate live blocks without a predecessor with blockarray[0]
    for (i = 0; i < blockCount; i++)
    {
        Block* b = blockArray[i];
        if (b && b->alwayslive && !b->pred)
        {
            Block* temp = blockArray[0];
            flowinsert(&temp->succ, b);
            flowinsert(&b->pred, temp);
        }
    }
}

/* main routine for creating flowgraph and dominator info */
void flows_only(void)
{
    BLOCKLIST* bl;
    int i;
    for (i = 0; i < blockCount; i++)
    {
        if (blockArray[i])
            blockArray[i]->succ = blockArray[i]->pred = nullptr;
    }

    RemoveDuplicateGotos();
    std::map<int, Block*> labels;
    basicFlowInfo(labels);
    gather_flowgraph(labels);
}
}  // namespace Optimizer
