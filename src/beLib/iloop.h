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
#include <unordered_set>
#include "containers.h"

namespace Optimizer
{
enum e_lptype
{
    LT_SINGLE,
    LT_MULTI,
    LT_ROOT,
    LT_BLOCK
};
struct Loop
{
    enum e_lptype type;
    int loopnum;
    struct Block* entry; /* will be the block for blocks */
    struct Loop* parent;
    struct _blocklist* successors;
};
extern SimpleVector<FastList<Loop*>> loopContains;
extern std::vector<TestableList<int>> blocksInLoop;
extern std::vector<std::list<std::list<int>>> loopInductionSets;
extern std::vector<Loop*> loopArray;
extern int loopCount;

void CancelInfinite(int orgBlockCount);
void RemoveInfiniteThunks(void);
void BuildLoopTree(void);
bool isAncestor(Loop* l1, Loop* l2);
void CalculateInduction(void);
}  // namespace Optimizer
