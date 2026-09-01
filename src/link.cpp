#include "link.hpp"

static const char *proc = "cc";
static const char *tack_o = "-o";
// NOTE: if this compiler ever ends up compiling for environments without libc +
// libffi, this constant will have to be updated to separate the two. For now,
// it's fine.
static const char *tack_std = "-leh -lffi";
// Since a host's CC is assumed to be capable of -compiling- additional programs
// that aren't in Eh, this argument needs to be tacked on if a user wants
// debugging symbols for all source files.
static const char *tack_debug = "-g";

// WINDOWS
// This is probably going to be wrong. I don't currently have a setup to test
// this and it's low-priority. I will do what I can to get it working properly,
// but do not expect great things for the interim.
#ifdef _WIN32
#include <sstream>
#include <windows.h>

// TODO: research this further
// This should conform (mostly) to CommandLineToArgvW?
static std::string escape_quotes(const std::string &arg) {
  // No annoying characters, return the string itself.
  if (arg.find_first_of(" \t\"") == std::string::npos && !arg.empty()) {
    return arg;
  }

  std::string result = "\"";

  for (size_t i = 0; i < arg.size(); ++i) {
    if (arg[i] == '"')
      result += "\\\"";
    else
      result += arg[i];
  }

  result += "\"";
  return result;
}

// Full disclosure: this was output from a clanker.
// I don't use Windows and have -zero- clue how to
// properly spawn a windows subprocess.
// --Treat this as scaffolding.
int link_program(CompilerContext const &ctx,
                 const std::vector<fs::path> &object_files) {

  // TODO: handle this properly later.
  //  -> the linker shouldn't be fed zero object files.
  if (object_files.empty())
    return -1;

  std::ostringstream cmd;
  cmd << proc;

  auto outfile_name = ctx.outfile_name();
  if (!outfile_name.empty()) {
    cmd << tack_o;
    cmd << escape_quotes(outfile_name) << " ";
  }

  // Add debugging arg if it's set.
  if (ctx.debug_symbols())
    cmd << tack_debug;

  for (size_t i = 0; i < object_files.size(); ++i) {
    if (i > 0)
      cmd << " ";

    cmd << escape_quotes(object_files[i]);
  }

  // Append the remaining tack-args to the cmd string.
  for (auto arg : ctx.tack_args()) {
    cmd << escape_quotes(arg);
  }

  // Since libeh.a currently relies on libffi for a small subset of functions
  // it needs to have -lffi tacked onto cmd with the stdlib.
  // -> these have to be appended last.
  if (!ctx.no_std())
    cmd << tack_std;

  auto cmd_str = cmd.str();

  // I'm not sure whether the null byte is needed here, or if str.data() is fine
  cmd_str.push_back('\0');

  STARTUPINFOA si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};

  BOOL res = CreateProccessA(nullptr, cmd_str.data(), nullptr, nullptr, FALSE,
                             0, nullptr, nullptr, &si, &pi);

  if (!ok)
    return -1;

  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD exit_code = 1;
  GetExitCodeProcess(pi.hProcess, &exit_code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);

  return static_cast<int>(exit_code);
}
// POSIX
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char **environ;

int link_program(CompilerContext const &ctx,
                 const std::vector<fs::path> &object_files) {

  // TODO: handle this properly later.
  //  -> the linker shouldn't be fed zero object files.
  if (object_files.empty())
    return -1;

  // Get a const ref to the tack_args.
  auto &tack_args = ctx.tack_args();

  std::vector<char *> argv;
  // cc + -o + filename + -lffi + -g + nullptr (at the end) + object files +
  // tack_args.
  argv.reserve(6 + object_files.size() + tack_args.size());

  argv.push_back(const_cast<char *>(proc));
  auto outfile_name = ctx.output_file_name();

  // Tack-o if there's an outfile name.
  // Otherwise, let cc handle the naming conventions.
  if (!outfile_name.empty()) {
    argv.push_back(const_cast<char *>(tack_o));
    argv.push_back(const_cast<char *>(outfile_name.c_str()));
  }

  // If debug symbols are set, pass the -g arg to the linker.
  if (ctx.debug_symbols()) {
    argv.push_back(const_cast<char *>(tack_debug));
  }

  // Push the files to link to argv.
  for (auto &ofile : object_files) {
    // This is fine, since ofiles live longer than the process.
    argv.push_back(const_cast<char *>(ofile.c_str()));
  }

  // Tack on lffi for libeh.a stdlib
  // Hopefully this can be removed soonish:
  // libeh.a builds a dynamic call to printf using libffi.
  // Nothing else does, at the moment,
  // and if that's the case (and Ehprintf) get implemented in Eh (or C without
  // libffi). then this can get removed.
  // --> If not linking with the stdlib, there's no reason to
  //     also link with libffi.
  if (!ctx.no_std())
    argv.push_back(const_cast<char *>(tack_std));

  // Append the remaining tack args to the cmd buffer.
  for (auto &arg : tack_args) {
    argv.push_back(const_cast<char *>(arg.c_str()));
  }

  argv.push_back(nullptr);

  pid_t pid;
  // Spawn the process.
  int status =
      posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ);

  // Failed to spawn.
  if (status != 0) {
    return -1;
  }

  int wait_status;
  // (i.e. nonzero return = Process error.)
  if (waitpid(pid, &wait_status, 0) == -1) {
    return -1;
  }

  if (WIFEXITED(wait_status)) {
    return WEXITSTATUS(wait_status);
  }

  return -1;
}
#endif
