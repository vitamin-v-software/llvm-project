
#include "types.h"
#include <cstdint>
#include <string>

namespace Commands {

std::string commandName(uint32_t enumValue) {
  switch (enumValue) {
#define X(name)                                                                \
  case name:                                                                   \
    return #name;
    COMMANDS_DATA
#undef X
  default:
    return "INVALID ENUM VALUE!!";
  }
}

} // namespace Commands

namespace AllocateKind {

std::string kindName(uint32_t enumValue) {
  switch (enumValue) {
#define X(name, _)                                                             \
  case name:                                                                   \
    return #name;
    ALLOCATE_KIND
#undef X
  default:
    return "INVALID ENUM VALUE!!";
  }
}

std::string kindLLVMEquivalentName(uint32_t enumValue) {
  switch (enumValue) {
#define X(name, llvmName)                                                      \
  case name:                                                                   \
    return #llvmName;
    ALLOCATE_KIND
#undef X
  default:
    return "INVALID ENUM VALUE!!";
  }
}

} // namespace AllocateKind
