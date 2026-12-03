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

#pragma once

#include <functional>
namespace Optimizer
{
enum e_fgtype
{
    F_NONE,
    F_TREE,
    F_DFSTREE,
    F_FORWARDEDGE,
    F_BACKEDGE,
    F_CROSSEDGE
};
extern std::vector<std::list<int>> flowPred, flowSucc;
extern QUAD *criticalThunks, **criticalThunkPtr;
extern int walkPreorder, walkPostorder;

void flowInit();

void CalculateEdges(Block* b);
enum e_fgtype getEdgeType(int first, int second);
bool matchesop(enum i_ops one, enum i_ops two);

bool CompareTypes(Optimizer::SimpleType* typ1, Optimizer::SimpleType* typ2, int exact);
int equalimode(Optimizer::IMODE* ap1, Optimizer::IMODE* ap2);
bool equalnode(Optimizer::SimpleExpression* left, Optimizer::SimpleExpression* right);
Optimizer::IMODE* make_immed(int size, long long i);
IMODE* make_parmadj(long i);

inline bool isarithmeticconst(SimpleExpression* e)
{
    switch (e->type)
    case se_i:
    case se_ui:
    case se_f:
    case se_fc:
    case se_fi:
        return true;
    return false;
}
inline bool isintconst(SimpleExpression* e)
{
    switch (e->type)
    case se_i:
    case se_ui:
        return true;
    return false;
}
inline bool isfloatconst(SimpleExpression* e)
{
    switch (e->type)
    case se_f:
        return true;
    return false;
}
inline bool iscomplexconst(SimpleExpression* e)
{
    switch (e->type)
    case se_fc:
        return true;
    return false;
}
inline bool isimaginaryconst(SimpleExpression* e)
{
    switch (e->type)
    case se_fi:
        return true;
    return false;
}
inline bool isconstaddress(SimpleExpression* exp)
{
    switch (exp->type)
    {
        case se_add:
            return (isconstaddress(exp->left) || isintconst(exp->left)) && (isconstaddress(exp->right) || isintconst(exp->right));
        case se_global:
            return exp->sp->storage_class != scc_external;
        case se_pc:
        case se_labcon:
            return true;
        case se_func:
            return !exp->ascall;
        case se_threadlocal:
        default:
            return false;
    }
}
SimpleExpression* anonymousVar(enum e_scc_type storage_class, SimpleType* tp);

Optimizer::SimpleSymbol* varsp(Optimizer::SimpleExpression* node);

void FGWalker(std::function<int(enum e_fgtype type, Block* parent, Block* b)> func, Block* cur, int fwd);
void WalkFlowgraph(Block* b, int fwd, std::function<int(enum e_fgtype type, Block* parent, Block* b)> func);
// have to do this to make the rtti happy in the face of infinite blocks
void MoveLabelsToExit(Block* b);
int RemoveCriticalEdges(enum e_fgtype type, Block* parent, Block* in);
void InsertLabel(Block* b, int label);
void MoveBlockTo(Block* b);
void SwapBranchSense(QUAD* jmp);
void UnlinkCritical(Block* s);
void RemoveCriticalThunks(void);
void flows_only(void);
void ReconstituteFlows();
}  // namespace Optimizer
