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
#include <cstring>
#include <cstdlib>
#include <ctime>
#include "be.h"
#include "winmode.h"
#include "Utils.h"
#include "ToolChain.h"
#include "CmdSwitch.h"
#include "ildata.h"
#include "SharedMemory.h"
#include <sstream>
#include <iostream>
#include "../version.h"
#include "config.h"
#include "ildata.h"
#include "iblock.h"
#include "output.h"
#include "configx86.h"
#include "invoke.h"
#include "gen.h"
#include "outasm.h"
#include "peep.h"
#include "outcode.h"
#include "igen.h"
#include "ilunstream.h"
#include "genins.h"
#include "stackalloc.h"
#include "localprotect.h"
#include "rewritex86.h"
#include "idefines.h"
#include "ilive.h"
#include "idom.h"
#include "issa.h"
#include "ipeep.h"
#include "ideadblock.h"
#include "iflowgraph.h"
#include "irc.h"
#include "irewrite.h"
#include "itemp.h"
#include "iout.h"

#ifdef HAVE_UNISTD_H
#    include <unistd.h>
#endif

#ifdef TARGET_OS_WINDOWS
#    define CONSOLE_DEVICE "con:"
#else
#    define CONSOLE_DEVICE "/dev/tty"
#endif

void diag(const char*, ...) {}

namespace Parser
{
int anonymousNotAlloc;
char outFile[260];
InstructionParser* instructionParser;
void IncrementQuadCount() {}
bool IsCompiler() { return true; }
}  // namespace Parser
namespace Optimizer
{
int noStackFrame;
unsigned termCount;
void SymbolManager::clear() { globalSymbols.clear(); }
};  // namespace Optimizer

namespace occx86
{

char infile[260];

static const char* occ_verbosity = nullptr;
static Optimizer::FunctionData* lastFunc;

static const int MAX_SHARED_REGION = 240 * 1024 * 1024;

/*-------------------------------------------------------------------------*/
void outputfile(char* buf, int len, const char* namein, const char* ext, bool obj)
{
    std::string name = namein;
    int index = name.find_last_of('#');
    std::string fileToCompile = name.substr(0, index);
    std::string as = name.substr(index + 1);
    std::string stem = fileToCompile;
    if (!as.empty() && (Utils::HasExt(stem.c_str(), as.c_str()) ||
                        (IsCompilerSource(fileToCompile.c_str()) && IsCompilerSource(("a" + as).c_str()))))
    {
        index = stem.find_last_of('.');
        stem = stem.substr(0, index);
    }
    Utils::StrCpy(buf, len, Optimizer::outputFileName.c_str());
    if (buf[0] && buf[strlen(buf) - 1] == '\\')
    {
        // output file is a path specification rather than a file name
        // just add our name and ext
        Utils::StrCat(buf, len, stem.c_str());
        Utils::AddExt(buf, ext);
    }
    else if (buf[0] == 0 || (obj && !Optimizer::cparams.prm_compileonly &&
                             !Optimizer::assembling))  // no output file specified, put the output wherever the input was...
    {
        Utils::StrCpy(buf, len, stem.c_str());
        char* p = (char*)strrchr(buf, '\\');
        char* q = (char*)strrchr(buf, '/');
        if (q > p)
            p = q;
        if (p)
            Utils::StrCpy(buf, len, p + 1);
        Utils::StrCat(buf, len, ext);
    }
    else
    {
        // use specified output file name
        if (obj)
            Utils::AddExt(buf, ext);
    }
}

void global(Optimizer::SimpleSymbol* sym, int flags)
{
    if (!sym->isinternal)
    {
        omf_globaldef(sym);
        if (Optimizer::cparams.prm_asmfile)
        {
            if (sym->storage_class != Optimizer::scc_localstatic && sym->storage_class != Optimizer::scc_static)
                Optimizer::bePrintf("[global %s]\n", sym->outputName);
        }

        if (flags & Optimizer::BaseData::DF_EXPORT)
        {
            oa_put_expfunc(sym);
        }
    }
    else
    {
        omf_localdef(sym);
    }
}
void ProcessData(Optimizer::BaseData* v)
{
    switch (v->type)
    {
        case Optimizer::DT_SEG:
            oa_enterseg((Optimizer::e_sg)v->i);
            break;
        case Optimizer::DT_SEGEXIT:
            break;
        case Optimizer::DT_DEFINITION:
            global(v->symbol.sym, v->symbol.i);
            oa_gen_strlab(v->symbol.sym);
            break;
        case Optimizer::DT_LABELDEFINITION:
            oa_put_label(v->i);
            break;
        case Optimizer::DT_RESERVE:
            oa_genstorage(v->i);
            break;
        case Optimizer::DT_SYM:
            oa_genref(v->symbol.sym, v->symbol.i);
            break;
        case Optimizer::DT_SRREF:
            oa_gensrref(v->symbol.sym, v->symbol.i, 0);
            break;
        case Optimizer::DT_PCREF:
            oa_genpcref(v->symbol.sym, v->symbol.i);
            break;
        case Optimizer::DT_FUNCREF:
            //        global(v->symbol.sym, v->symbol.i);
            break;
        case Optimizer::DT_LABEL:
            oa_gen_labref(v->i);
            break;
        case Optimizer::DT_LABDIFFREF:
            outcode_gen_labdifref(v->diff.l1, v->diff.l2);
            break;
        case Optimizer::DT_STRING:
            oa_genstring(v->astring.str, v->astring.i);
            break;
        case Optimizer::DT_BIT:
            break;
        case Optimizer::DT_BOOL:
            oa_genint(Optimizer::chargen, v->i);
            break;
        case Optimizer::DT_BYTE:
            oa_genint(Optimizer::chargen, v->i);
            break;
        case Optimizer::DT_USHORT:
            oa_genint(Optimizer::shortgen, v->i);
            break;
        case Optimizer::DT_UINT:
            oa_genint(Optimizer::intgen, v->i);
            break;
        case Optimizer::DT_ULONG:
            oa_genint(Optimizer::longgen, v->i);
            break;
        case Optimizer::DT_ULONGLONG:
            oa_genint(Optimizer::longlonggen, v->i);
            break;
        case Optimizer::DT_16:
            oa_genint(Optimizer::u16gen, v->i);
            break;
        case Optimizer::DT_32:
            oa_genint(Optimizer::u32gen, v->i);
            break;
        case Optimizer::DT_ENUM:
            oa_genint(Optimizer::intgen, v->i);
            break;
        case Optimizer::DT_FLOAT:
            oa_genfloat(Optimizer::floatgen, &v->f);
            break;
        case Optimizer::DT_DOUBLE:
            oa_genfloat(Optimizer::doublegen, &v->f);
            break;
        case Optimizer::DT_LDOUBLE:
            oa_genfloat(Optimizer::longdoublegen, &v->f);
            break;
        case Optimizer::DT_CFLOAT:
            oa_genfloat(Optimizer::floatgen, &v->c.r);
            oa_genfloat(Optimizer::floatgen, &v->c.i);
            break;
        case Optimizer::DT_CDOUBLE:
            oa_genfloat(Optimizer::doublegen, &v->c.r);
            oa_genfloat(Optimizer::doublegen, &v->c.i);
            break;
        case Optimizer::DT_CLONGDOUBLE:
            oa_genfloat(Optimizer::longdoublegen, &v->c.r);
            oa_genfloat(Optimizer::longdoublegen, &v->c.i);
            break;
        case Optimizer::DT_ADDRESS:
            oa_genaddress(v->i);
            break;
        case Optimizer::DT_VIRTUAL:
            oa_gen_virtual(v->symbol.sym, v->symbol.i);
            if (v->symbol.sym->isexport)
                oa_put_expfunc(v->symbol.sym);
            break;
        case Optimizer::DT_ENDVIRTUAL:
            oa_gen_endvirtual(v->symbol.sym);
            break;
        case Optimizer::DT_ALIGN:
            oa_align(v->i);
            break;
        case Optimizer::DT_VTT:
            oa_gen_vtt(v->symbol.i, v->symbol.sym);
            break;
        case Optimizer::DT_IMPORTTHUNK:
            oa_gen_importThunk(v->symbol.sym);
            break;
        case Optimizer::DT_VC1:
            oa_gen_vc1(v->symbol.sym);
            break;
        case Optimizer::DT_AUTOREF:
            oa_genint(Optimizer::intgen, v->symbol.sym->offset + v->symbol.i);
            break;
            break;
    }
}
void Optimize(Optimizer::SimpleSymbol* currentFunc)
{
    Optimizer::flows_only();
    ;
    Optimizer::doms_only(true);
    Optimizer::InitTempInfo();
    Optimizer::CreateAssemblyTemps();
    Optimizer::definesInfo();
    Optimizer::liveVariables();
    Optimizer::Precolor(false);
    Optimizer::RearrangePrecolors();
    /* backend modifies ICODE to improve code generation */
    examine_icode(Optimizer::intermed_head);
    /* register allocation - this first where we go into SSA form and backi s because
     * at this point for global allocation we had to reuse original
     * register names, but the register allocation phase works better
     * when registers are disentangled and have smaller lifetimes
     *
     * while we are back in SSA form we do some improvements to the code that will
     * help in register allocation and code generation.
     */
    Optimizer::TranslateToSSA();
    /* lower for backend, e.g. do transformations that will improve the eventual
     * code gen, such as picking scaled indexed modes, moving constants, etc...
     */
    Optimizer::Prealloc(1);
    Optimizer::TranslateFromSSA(true);
    Optimizer::peep_icode(false, Optimizer::dontOptimizeFunction); /* peephole optimizations at the ICODE level */
    Optimizer::RemoveCriticalThunks();
    removeDead(Optimizer::blockArray[0]); /* remove dead blocks */
    /* now do the actual allocation */
    if (!(Optimizer::chosenAssembler->arch->denyopts & DO_NOREGALLOC))
    {
        AllocateRegisters(Optimizer::intermed_head);
        /* backend peephole optimization can sometimes benefit by knowing what is live */

        Optimizer::CalculateBackendLives();
    }
    Optimizer::peep_icode(true, Optimizer::dontOptimizeFunction); /* we do branche opts last to not interfere with other opts */
}
void ProcessFunction(Optimizer::FunctionData* fd)
{
    bool hasCanary = Optimizer::HasCanary(fd);
    // part of the runtime relies on EBP of the caller being set properly...
    Parser::anonymousNotAlloc = 0;
    CreateTempsAndBlocks(fd);
    Optimize(Optimizer::currentFunction);

    if (!(Optimizer::chosenAssembler->arch->denyopts & DO_NOREGALLOC))
        Optimizer::AllocateStackSpace(hasCanary ? Optimizer::chosenAssembler->arch->type_sizes->a_addr : 0);
    Optimizer::FillInPrologue(Optimizer::intermed_head, Optimizer::currentFunction);
    // canary has priority over runtime checks so it must be first...
    if (hasCanary)
        CreateCanaryStubs(Optimizer::intermed_head, Optimizer::intermed_tail, Optimizer::currentFunction);
    // order is important on these next two, to get the stack initialized properly
    CreateBufferOverflowStubs(Optimizer::intermed_head, Optimizer::intermed_tail);
    CreateUninitializedVariableStubs(Optimizer::intermed_head, Optimizer::intermed_tail);
    oFree();
    generate_instructions(Optimizer::intermed_head);
    flush_peep(Optimizer::currentFunction, nullptr);
}
bool ProcessData(const char* name)
{
    if (Optimizer::cparams.prm_asmfile)
    {
        char buf[260];
        outputfile(buf, sizeof(buf), name, Optimizer::assemblerFileExtension.c_str(), true);
        InsertExternalFile(buf);
        Optimizer::outputFile = fopen(buf, "w");
        if (!Optimizer::outputFile)
            return false;
        oa_header(buf, "OCC Version " STRING_VERSION);
        oa_setalign(2, Optimizer::dataAlign, Optimizer::bssAlign, Optimizer::constAlign);
    }
    std::deque<Optimizer::BaseData*> cache;
    // this next is done by destroying the data, because the localprotect stuff adds to the end and destroys
    // the iteration.
    while (!Optimizer::baseData.empty())
    {
        auto v = Optimizer::baseData.front();
        cache.push_back(v);
        Optimizer::baseData.pop_front();
        if (v->type == Optimizer::DT_FUNC)
        {
            lastFunc = v->funcData;
            Optimizer::temporarySymbols = v->funcData->temporarySymbols;
            Optimizer::functionVariables = v->funcData->variables;
            //            blockCount = v->funcData->blockCount;
            //            exitBlock = v->funcData->exitBlock;
            //            tempCount = v->funcData->tempCount;
            //            functionHasAssembly = v->funcData->hasAssembly;
            Optimizer::intermed_head = v->funcData->instructionList;
            Optimizer::intermed_tail = Optimizer::intermed_head;
            while (Optimizer::intermed_tail && Optimizer::intermed_tail->fwd)
                Optimizer::intermed_tail = Optimizer::intermed_tail->fwd;
            Optimizer::fltexp = v->funcData->fltexp;
            Optimizer::fastcallAlias = v->funcData->fastcallAlias;
            Optimizer::currentFunction = v->funcData->name;
            Optimizer::currentFunction->ellipsePos = v->funcData->ellipsePos;
            Optimizer::noStackFrame = Optimizer::currentFunction->noStackFrame;
            Optimizer::tempCount = v->funcData->tempCount;
            Optimizer::blockCount = v->funcData->blockCount;
            Optimizer::exitBlock = v->funcData->exitBlock;
            Optimizer::computedLabels = v->funcData->computedLabels;
            ProcessFunction(v->funcData);
        }
        else
        {
            ProcessData(v);
        }
    }
    Optimizer::baseData = std::move(cache);

    if (Optimizer::cparams.prm_asmfile)
    {
        oa_end_generation();
        for (auto v : Optimizer::externals)
        {
            if (v)
            {
                oa_put_extern(v, 0);
                if (v->isimport)
                {
                    oa_put_impfunc(v, v->importfile);
                }
            }
        }
        oa_trailer();
        fclose(Optimizer::outputFile);
        Optimizer::outputFile = nullptr;
    }
    return true;
}

bool LoadFile(SharedMemory* optimizerMem)
{
    Optimizer::SymbolManager::clear();
    Optimizer::InitIntermediate();
    bool rv = Optimizer::InputIntermediate(optimizerMem);
    Optimizer::SelectBackendData();
    dbginit();
    outcode_file_init();
    Optimizer::oinit();
    oa_ini();
    o_peepini();
    omfInit();
    regInit();
    Optimizer::alloc_init();
    Optimizer::flowInit();
    Optimizer::SSAInit();
    Optimizer::localprotect_init();
    Optimizer::rewrite_x86_init();
    return rv;
}
bool SaveFile(const char* name)
{
    if (!Optimizer::cparams.prm_asmfile)
    {
        Utils::StrCpy(infile, name);
        outputfile(Parser::outFile, sizeof(Parser::outFile), name, Optimizer::chosenAssembler->objext, true);
        InsertExternalFile(Parser::outFile);
        Optimizer::outputFile = fopen(Parser::outFile, "wb");
        if (!Optimizer::outputFile)
            return false;
        if (Optimizer::cparams.prm_browse)
        {
            outputfile(Parser::outFile, sizeof(Parser::outFile), name, ".cbr", true);
            // have to readd the extension in case /o was specified
            Utils::StripExt(Parser::outFile);
            Utils::AddExt(Parser::outFile, ".cbr");
            Optimizer::browseFile = fopen(Parser::outFile, "wb");
            if (!Optimizer::browseFile)
                return false;
        }
        oa_end_generation();
        for (auto v : Optimizer::externals)
        {
            if (v)
            {
                oa_put_extern(v, 0);
                if (v->isimport)
                {
                    oa_put_impfunc(v, v->importfile);
                }
            }
        }
        oa_setalign(2, Optimizer::dataAlign, Optimizer::bssAlign, Optimizer::constAlign);
        output_obj_file();
        fclose(Optimizer::outputFile);
    }
    if (Optimizer::cparams.prm_icdfile)
    {
        std::string name1 = name;
        int index = name1.find_last_of('#');
        std::string fileToCompile = name1.substr(0, index);
        std::string as = name1.substr(index + 1);
        std::string stem = std::move(fileToCompile);
        if (!as.empty() && Utils::HasExt(stem.c_str(), as.c_str()))
        {
            index = stem.find_last_of('.');
            stem = stem.substr(0, index);
        }
        Optimizer::icdFile = fopen((stem + ".icd3").c_str(), "w");
        if (!Optimizer::icdFile)
            return false;
        Optimizer::OutputIcdFile();
        fclose(Optimizer::icdFile);
        Optimizer::icdFile = nullptr;
    }
    return true;
}
int InvokeParser(int argc, char** argv, SharedMemory* parserMem)
{
    std::string args;
    for (int i = 1; i < argc; i++)
    {
        if (args.size())
            args += " ";
        std::string curArg = argv[i];
        if (curArg[curArg.size() - 1] == '\\')
            curArg += "\\";
        Utils::ReplaceAll(curArg, "\"", "\\\"");
        args += std::string("\"") + curArg + "\"";
    }

    return ToolChain::ToolInvoke("occparse", occ_verbosity, "-! --architecture \"x86;%s\" %s", parserMem->Name().c_str(),
                                 args.c_str());
}
int InvokeOptimizer(SharedMemory* parserMem, SharedMemory* optimizerMem)
{
    return ToolChain::ToolInvoke("occopt", occ_verbosity, "-! -S %s %s", parserMem->Name().c_str(), optimizerMem->Name().c_str());
}
}  // namespace occx86
int main(int argc, char* argv[]) MAINTRY
{
    using namespace occx86;
    bool showBanner = true;
    bool hasi = false;
    bool haso = false;
    for (int i = 0; i < argc; i++)
        if (argv[i][0] == '-' || argv[i][0] == '/')
        {
            if (!strcmp(&argv[i][1], "v"))
            {
                showBanner = false;
            }
            if (!strcmp(&argv[i][1], "M") || !strcmp(&argv[i][1], "MM"))
            {
                showBanner = false;
            }
            else if (argv[i][1] == '!' || !strcmp(argv[i], "--nologo"))
            {
                showBanner = false;
            }
            else if (!strncmp(&argv[i][1], "print", 5) || !strncmp(&argv[i][1], "dump", 4))
            {
                showBanner = false;
            }
            else if (!strncmp(&argv[i][1], "-print", 6) || !strncmp(&argv[i][1], "-dump", 5))
            {
                showBanner = false;
            }
            else if (!strcmp(&argv[i][1], "i"))
            {
                hasi = true;
            }
            else if (!strcmp(&argv[i][1], "o" CONSOLE_DEVICE))
            {
                haso = true;
            }
        }
    if (showBanner && !(haso && hasi))
        ToolChain::ShowBanner();
    fflush(stdout);
    Utils::SetEnvironmentToPathParent("ORANGEC");
    unsigned startTime, stopTime;

    if (!Utils::HasLocalExe("occopt") || !Utils::HasLocalExe("occparse"))
    {
        Utils::Fatal("cannot find 'occopt.exe' or 'occparse.exe'");
    }
    for (auto p = argv; *p; p++)
    {
        if (strstr(*p, "/y") || strstr(*p, "-y"))
            occ_verbosity = "";
    }
    auto optimizerMem = new SharedMemory(MAX_SHARED_REGION);
    optimizerMem->Create();
    int rv = 0;
    if (argc == 2 && Utils::HasExt(argv[1], ".icf"))
    {
        FILE* fil = fopen(argv[1], "rb");
        if (fil)
        {
            Optimizer::ReadMappingFile(optimizerMem, fil);
            fclose(fil);
        }
        else
        {
            Utils::Fatal("cannot open input file");
        }
    }
    else
    {
        auto parserMem = new SharedMemory(MAX_SHARED_REGION);
        parserMem->Create();
        rv = InvokeParser(argc, argv, parserMem);
        if (!rv)
            rv = InvokeOptimizer(parserMem, optimizerMem);
        delete parserMem;
    }
    if (!rv)
    {
        if (!LoadFile(optimizerMem))
        {
            Utils::Fatal("internal error: could not load intermediate file");
        }
        if (!Optimizer::syntaxOnly && !Optimizer::dontProcessCode)
        {
            if (Optimizer::cparams.prm_displaytiming)
            {
                startTime = clock();
            }
            for (const auto& v : Optimizer::toolArgs)
            {
                InsertOption(v);
            }
            for (const auto& f : Optimizer::backendFiles)
            {
                InsertExternalFile(f);
            }
            std::list<std::string> files = Optimizer::inputFiles;
            if (files.size())
            {
                if (!ProcessData(files.front().c_str()) || !SaveFile(files.front().c_str()))
                    Utils::Fatal("File I/O error");
                files.pop_front();
            }
            for (const auto& p : files)
            {
                if (!LoadFile(optimizerMem))
                    Utils::Fatal("internal error: could not load intermediate file");
                if (!ProcessData(p.c_str()))
                    Utils::Fatal("File I/O error");
                if (!SaveFile(p.c_str()))
                    Utils::Fatal("Cannot open '%s' for write", Parser::outFile);
            }
            if (Optimizer::cparams.prm_displaytiming)
            {
                stopTime = clock();
                printf("occ timing: %d.%03d\n", (stopTime - startTime) / 1000, (stopTime - startTime) % 1000);
            }
            rv = RunExternalFiles();
        }
    }
    delete optimizerMem;
    return rv;
}
MAINCATCH
