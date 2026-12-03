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
#include "beinterfdefs.h"
#include <cstdio>
#include <ctime>
#include "CmdSwitch.h"
#include "Utils.h"
#include "ToolChain.h"
#include "config.h"
#include "ildata.h"
#include "SharedMemory.h"
#include "ildata.h"
#include "OptUtils.h"
#include "iblock.h"
#include "ilocal.h"
#include "issa.h"
#include "memory.h"
#include "ipeep.h"
#include "configx86.h"
#include "configmsil.h"
#include "ilive.h"
#include "iflow.h"
#include "irc.h"
#include "irewrite.h"
#include "iout.h"
#include "output.h"
#include "ilstream.h"
#include "ilunstream.h"
#include "iconst.h"
#include "optmodules.h"
#include "igcse.h"
#include "iloop.h"
#include "localprotect.h"
#include "stackalloc.h"
#include "newoperator.h"
#include "itemp.h"
#include "iflowgraph.h"
#include "idefines.h"
#include "idom.h"

int noStackTrace;
namespace Parser
{
void IncrementQuadCount() {}
int anonymousNotAlloc;
bool IsCompiler() { return true; }
}  // namespace Parser

namespace Optimizer
{
int noStackFrame;
CmdSwitchParser SwitchParser;
CmdSwitchBool single(SwitchParser, 's', false, {"single"});
CmdSwitchBool WriteIcdFile(SwitchParser, 'Y', false);
CmdSwitchCombineString output(SwitchParser, 'o');
CmdSwitchBool displayTiming(SwitchParser, 't');
CmdSwitchCombineString prm_flags(SwitchParser, 'f', ';');
CmdSwitchBool useSharedMemory(SwitchParser, 'S');
CmdSwitchString prm_verbosity(SwitchParser, 'y');
CmdSwitchString prm_optimize(SwitchParser, 'O', ';');

const char* helpText =
    R"help([options] inputfile

This program is the optimizer for Orange C

-f{flag}     set or clear a flag
-o{file}     set output file (in file mode)
--single     don't open internal file list
-t           display timing info
-y[...]      set verbosity
Ox           optimization control
-S use shared memory
-Y output icd file

Optimization control: 
)help" OPTIMIZATION_DESCRIPTION
    R"help(
Flags:\n"
)help" OPTMODULES_DESCRIPTION

    "\nTime: __TIME__  Date: " __DATE__;

const char* usageText = "[options] inputfile";

bool InputIntermediate(SharedMemory* mem);
void OutputIntermediate(SharedMemory* mem);

static const int MAX_SHARED_REGION = 500 * 1024 * 1024;

/* coming into this routine we have two major requirements:
 * first, imodes that describe the same thing are the same object
 * second, identical expressions can be identified in that the temps
 * 		involved each time the expression is evaluated are the same
 */

void InternalConflict(QUAD*) {}
void Optimize(SimpleSymbol* funcsp)
{
    // printf("optimization start\n");
    weed_goto();

    /*
     * icode optimizations goes here.  Note that LCSE is done through
     * DAG construction during the actual construction of the blocks
     * so- it is already done at this point.
     *
     * Order IS important!!!!!!!!! be careful!!!!!
     *
     * note that some of these optimizations make changes to the code,
     * with the exception of the actual global optimization pass we are
     * never really deleting dead code at the time we make changes
     * becase we aren't 100% certain what will really be dead
     * we do separate dead-code passes occasionally to clean it up
     */
    /* Global opts */

    flows_and_doms();
    gatherLocalInfo(functionVariables);
    InstructionDefinesSsa.resize(tempCount + 200);
    BlockDefinesSsa.resize(tempCount + 200);
    InstructionUsesSsa.resize(tempCount + 200);
    RunOptimizerModules();
    if ((cparams.prm_optimize_for_speed || cparams.prm_optimize_for_size) && !dontOptimizeFunction)
    {
        if (cparams.icd_flags & ICD_QUITEARLY)
            return;
    }
    else
    {
        RemoveCriticalThunks();
        RemoveInfiniteThunks();
    }
}

void ProcessFunction(FunctionData* fd)
{
    // part of the runtime relies on EBP of the caller being set properly...
    currentFunction->noStackFrame &= !Optimizer::cparams.prm_stackprotect;

    noStackFrame = currentFunction->noStackFrame;
    Parser::anonymousNotAlloc = 0;
    CreateTempsAndBlocks(fd);
    Optimize(currentFunction);

    oFree();
}
void ProcessFunctions()
{
    std::deque<BaseData*> queue;
    for (auto v : baseData)
    {
        if (v->type == DT_FUNC)
        {
            queue.push_back(v);
        }
    }
    for (auto v : queue)
    {
        temporarySymbols = v->funcData->temporarySymbols;
        functionVariables = v->funcData->variables;
        computedLabels = v->funcData->computedLabels;
        blockCount = v->funcData->blockCount;
        exitBlock = v->funcData->exitBlock;
        fastcallAlias = v->funcData->fastcallAlias;
        tempCount = v->funcData->tempCount;
        dontOptimizeFunction = v->funcData->dontOptimize;
        intermed_head = v->funcData->instructionList;
        intermed_tail = intermed_head;
        while (intermed_tail && intermed_tail->fwd)
            intermed_tail = intermed_tail->fwd;
        fltexp = v->funcData->fltexp;
        currentFunction = v->funcData->name;
        loadHash = v->funcData->loadHash;
        ProcessFunction(v->funcData);
        v->funcData->temporarySymbols = temporarySymbols;
        v->funcData->variables = functionVariables;
        v->funcData->blockCount = blockCount;
        v->funcData->exitBlock = exitBlock;
        v->funcData->fastcallAlias = fastcallAlias;
        v->funcData->tempCount = tempCount;
        v->funcData->instructionList = intermed_head;
        v->funcData->fltexp = fltexp;
    }
}
bool LoadFile(SharedMemory* parserMem)
{
    bool rv = InputIntermediate(parserMem);
    flowInit();
    SSAInit();
    oinit();
    constoptinit();
    SelectBackendData();
    return rv;
}
void SaveFile(std::string& name, SharedMemory* optimizerMem)
{
    OutputIntermediate(optimizerMem);
    if (WriteIcdFile.GetValue() || (cparams.prm_icdfile && !name.empty()))
    {
        int index = name.find_last_of('#');
        std::string fileToCompile = name.substr(0, index);
        std::string as = name.substr(index + 1);
        std::string stem = std::move(fileToCompile);
        if (!as.empty() && Utils::HasExt(stem.c_str(), as.c_str()))
        {
            index = stem.find_last_of('.');
            stem = stem.substr(0, index);
        }
        icdFile = fopen((stem + ".icd2").c_str(), "w");
        if (!icdFile)
            return;
        OutputIcdFile();
        fclose(icdFile);
        icdFile = nullptr;
    }
    InitIntermediate();
    localFree();
    globalFree();
}
void ParseParams(CmdFiles& files)
{
    std::vector<std::string> checks = Utils::split(prm_optimize.GetValue());
    for (auto&& v : checks)
    {
        if (v.size() >= 1)
        {
            Optimizer::optimize_setup('O', v.c_str());
        }
    }
    if (ParseOptimizerParams(prm_flags.GetValue()) != "")
        ToolChain::Usage(usageText);
    if (prm_verbosity.GetExists())
    {
        cparams.verbosity = 1 + prm_verbosity.GetValue().size();
    }
}
}  // namespace Optimizer
int main(int argc, char* argv[]) MAINTRY
{
    using namespace Optimizer;
    unsigned startTime, stopTime;
    auto files = ToolChain::StandardToolStartup(SwitchParser, argc, argv, usageText, helpText);
    cparams.optimizer_modules = ~0;
    bool fileMode = true;
    if (useSharedMemory.GetValue())
    {
        if (files.size() != 3)
        {
            ToolChain::Usage(usageText);
        }
        fileMode = false;
    }
    else if (files.size() != 2)
    {
        ToolChain::Usage(usageText);
    }

    cparams.prm_icdfile |= WriteIcdFile.GetValue();

    SharedMemory* parserMem = nullptr;
    SharedMemory* optimizerMem = nullptr;
    std::string outputFile;
    if (fileMode)
    {
        if (output.GetExists())
        {
            outputFile = output.GetValue();
        }
        else
        {
            outputFile = files[1].Name + "2";
        }
        FILE* fil = fopen(files[1].Name.c_str(), "rb");
        if (fil)
        {
            parserMem = new SharedMemory(MAX_SHARED_REGION);
            parserMem->Create();
            Optimizer::ReadMappingFile(parserMem, fil);
            fclose(fil);
            optimizerMem = new SharedMemory(MAX_SHARED_REGION);
            optimizerMem->Create();
        }
        else
        {
            Utils::Fatal("cannot open input file");
        }
    }
    else
    {
        parserMem = new SharedMemory(0, files[1].Name.c_str());
        optimizerMem = new SharedMemory(0, files[2].Name.c_str());
        if (!parserMem->Open() || !optimizerMem->Open())
        {
            Utils::Fatal("invalid shared memory specifiers");
        }
    }
    if (!LoadFile(parserMem))
        Utils::Fatal("internal error: could not load intermediate file");
    Optimizer::ParseParams(files);
    Optimizer::OptimizerStats();
    if (Optimizer::cparams.prm_displaytiming || displayTiming.GetValue())
    {
        startTime = clock();
    }
    ProcessFunctions();
    std::string aa = inputFiles.size() ? inputFiles.front() : "";
    SaveFile(aa, optimizerMem);
    if (architecture != ARCHITECTURE_MSIL || (cparams.prm_compileonly && !cparams.prm_asmfile))
    {
        if (!single.GetValue() && inputFiles.size())
        {
            std::list<std::string> files = inputFiles;
            files.pop_front();
            for (auto p : files)
            {
                if (!LoadFile(parserMem))
                    Utils::Fatal("internal error: could not load intermediate file");
                ProcessFunctions();
                SaveFile(p, optimizerMem);
            }
        }
    }
    if (fileMode)
    {
        // compile to file
        FILE* fil = fopen(outputFile.c_str(), "wb");
        if (!fil)
            Utils::Fatal("Cannot open '%s' for write", outputFile.c_str());
        Optimizer::WriteMappingFile(optimizerMem, fil);
        fclose(fil);
    }
    delete parserMem;
    delete optimizerMem;
    if (Optimizer::cparams.prm_displaytiming || displayTiming.GetValue())
    {
        stopTime = clock();
        printf("occopt timing: %d.%03d\n", (stopTime - startTime) / 1000, (stopTime - startTime) % 1000);
    }
    return 0;
}
MAINCATCH
