
#ifndef TYPES_H
#define TYPES_H

#include <cstdint>
#include <string>

namespace Commands {
// Commands sent from client to server
#define COMMANDS_DATA                                                          \
  X(EXIT)                                                                      \
  X(GET_TRIPLE_ARCH)                                                           \
  X(PLUGIN_INIT)                                                               \
  X(GET_MAGIC_ELF_BITS)                                                        \
  X(IS_IMAGE_COMPATIBLE)                                                       \
  X(IS_DATA_EXCHANGEABLE)                                                      \
  X(DEVICE_INIT)                                                               \
  X(DEVICE_DEINIT)                                                             \
  X(GET_STACK_SIZE)                                                            \
  X(SET_STACK_SIZE)                                                            \
  X(GET_HEAP_SIZE)                                                             \
  X(SET_HEAP_SIZE)                                                             \
  X(LOAD_BINARY_IMPL)                                                          \
  X(ALLOCATE)                                                                  \
  X(FREE)                                                                      \
  X(SHOULD_SETUP_DEVICE_ENVIRONMENT)                                           \
  X(SET_CONTEXT)                                                               \
  X(DATA_LOCK_IMPL)                                                            \
  X(DATA_UNLOCK_IMPL)                                                          \
  X(GET_GLOBAL_METADATA)                                                       \
  X(DATA_SUBMIT)                                                               \
  X(DATA_RETRIEVE)                                                             \
  X(DATA_EXCHANGE_IMPL)                                                        \
  X(OBTAIN_INFO_IMPL)                                                          \
  X(SYNCHRONIZE_IMPL)                                                          \
  X(QUERY_ASYNC_IMPL)                                                          \
  X(INIT_ASYNC_INFO_IMPL)                                                      \
  X(INIT_DEVICE_INFO_IMPL)                                                     \
  X(GET_DEFAULT_NUM_THREADS)                                                   \
  X(GET_MAX_NUM_THREADS)                                                       \
  X(GET_DEFAULT_NUM_BLOCKS)                                                    \
  X(IS_PINNED_PTR)                                                             \
  X(LAUNCH_IMPL)                                                               \
  X(GET_GRID_VALUES)

enum Commands {
#define X(name) name,
  COMMANDS_DATA
#undef X
};

std::string commandName(uint32_t enumValue);

} // namespace Commands

namespace Responses {

namespace Generic {
// Generic success or error responses (representing Plugin::success() or
// Plugin::error(...))
enum GENERIC_Response {
  SUCCESS,
  ERROR,
};
} // namespace Generic

namespace Bool {
// Generic true or false responses
enum BOOL_Response {
  TRUE = 1,
  FALSE = 0,
};
} // namespace Bool

namespace GetTripleArch {
// Responses for the GET_TRIPLE_ARCH command
enum GET_TRIPLE_ARCH_Response {
  riscv64,
  x86_64,
  aarch64,
  unknown,
};
} // namespace GetTripleArch

namespace GetMagicElfBits {
// Responses for the GET_MAGIC_ELF_BITS command
enum GET_MAGIC_ELF_BITS_Response {
  riscv,
  x86,
  aarch64,
  unknown,
};
} // namespace GetMagicElfBits

} // namespace Responses

namespace AllocateKind {
// Allocate's "Kind" enum values to decouple server from llvm's enum
#define ALLOCATE_KIND                                                          \
  X(DEFAULT, TARGET_ALLOC_DEFAULT)                                             \
  X(DEVICE, TARGET_ALLOC_DEVICE)                                               \
  X(DEVICE_NON_BLOCKING, TARGET_ALLOC_DEVICE_NON_BLOCKING)                     \
  X(HOST, TARGET_ALLOC_HOST)                                                   \
  X(SHARED, TARGET_ALLOC_SHARED)

enum AllocateKind {
#define X(name, _) name,
  ALLOCATE_KIND
#undef X
};

std::string kindName(uint32_t enumValue);
std::string kindLLVMEquivalentName(uint32_t enumValue);

} // namespace AllocateKind

#endif // TYPES_H
