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

#include "ioptimizer.h"
#include <stack>
#include "beinterfdefs.h"
#include "config.h"

namespace Optimizer
{
std::unordered_map<unsigned long long, Optimizer::SimpleSymbol*> SymbolManager::symbols;
std::unordered_map<std::string, Optimizer::SimpleSymbol*> SymbolManager::globalSymbols;

Optimizer::SimpleExpression* GetSymRef(Optimizer::SimpleExpression* n)
{
    Optimizer::SimpleExpression* rv = nullptr;
    std::stack<Optimizer::SimpleExpression*> st;
    st.push(n);
    while (!st.empty())
    {
        Optimizer::SimpleExpression* exp = st.top();
        st.pop();
        switch (exp->type)
        {
            case Optimizer::se_labcon:
            case Optimizer::se_global:
            case Optimizer::se_auto:
            case Optimizer::se_absolute:
            case Optimizer::se_pc:
            case Optimizer::se_threadlocal:
                return exp;
            case Optimizer::se_tempref:
                if (st.empty())
                    return nullptr;
                continue;
            default:
                if (exp->type != Optimizer::se_i && exp->type != Optimizer::se_ui && exp->type != Optimizer::se_f &&
                    exp->type != Optimizer::se_fi && exp->type != Optimizer::se_fc)
                {
                    if (exp->right)
                    {
                        st.push(exp->right);
                    }
                    if (exp->left)
                    {
                        st.push(exp->left);
                    }
                }
                break;
        }
    }
    return rv;
}
Optimizer::SimpleSymbol* SymbolManager::Get(const char* name)
{
    auto it = globalSymbols.find(name);
    if (it == globalSymbols.end())
        return nullptr;
    return it->second;
}
void SymbolManager::Put(Optimizer::SimpleSymbol* sym) { globalSymbols[sym->name] = sym; }
}  // namespace Optimizer
