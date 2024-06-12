
#include "protobuf_server_child.h"
#include "SocketCommunicator.h"
#include "childs.h"
#include "log.h"
#include "messagesOps.h"
#include "types.h"

#include <dlfcn.h>
#include <ffi.h>
#include <sstream>

ProtobufServerProcess::ProtobufServerProcess(bool logEnabled)
    : entryMap({}), logEnabled(logEnabled){};
ProtobufServerProcess::~ProtobufServerProcess(){};

void ProtobufServerProcess::code(Socket socket) {

  pid_t pid = getpid();
  int32_t deviceId, numDevices;
  uint64_t stackSize = 0, heapSize = 0;

  EPI_NG::log::logMsg(
      EPI_NG::log::format("Child launched with socket: {}", socket.toString()),
      logEnabled);

  try {
    bool exit = false;
    {
      SocketCommunicator comm(&socket);

      while (!exit) {
        // Read serialized data from the socket
        std::string buffer;

        buffer = comm.read();

        // Parse into a top-level Command
        Command request;
        request.ParseFromString(buffer);

        EPI_NG::log::logMsg(
            EPI_NG::log::format("Child {} received new command: {}", pid,
                                Commands::commandName(request.command())),
            logEnabled);

        Response response;
        response.set_message("");
        switch (request.command()) {
        case Commands::EXIT:
          exit = true;
          response.set_response(Responses::Generic::SUCCESS);
          break;
        case Commands::GET_TRIPLE_ARCH:
          response.set_response(getTripleArch());
          break;
        case Commands::PLUGIN_INIT:
          response.set_response(1);
          break;
        case Commands::GET_MAGIC_ELF_BITS:
          response.set_response(getMagicElfBits());
          break;
        case Commands::IS_IMAGE_COMPATIBLE:
          response.set_response(Responses::Bool::TRUE);
          break;
        case Commands::IS_DATA_EXCHANGEABLE:
          response.set_response(Responses::Bool::FALSE);
          break;
        case Commands::DEVICE_INIT: {
          CommandDeviceInit requestPayload;
          requestPayload.ParseFromString(request.payload());
          deviceId = requestPayload.device_id();
          numDevices = requestPayload.num_devices();
          EPI_NG::log::logMsg(
              EPI_NG::log::format(
                  "DEVICE_INIT: received deviceId: {} and numDevices: {}",
                  deviceId, numDevices),
              logEnabled);
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::DEVICE_DEINIT: {
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::GET_STACK_SIZE: {
          Size payloadObj;
          payloadObj.set_size(stackSize);
          std::string payload;
          payloadObj.SerializeToString(&payload);
          EPI_NG::log::logMsg(
              EPI_NG::log::format("GET_STACK_SIZE: returning: {}", stackSize),
              logEnabled);
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(payload);
          break;
        }
        case Commands::SET_STACK_SIZE: {
          Size payloadObj;
          payloadObj.ParseFromString(request.payload());
          stackSize = payloadObj.size();
          EPI_NG::log::logMsg(
              EPI_NG::log::format("SET_STACK_SIZE: received stackSize: {}",
                                  stackSize),
              logEnabled);
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::GET_HEAP_SIZE: {
          Size payloadObj;
          payloadObj.set_size(heapSize);
          std::string payload;
          payloadObj.SerializeToString(&payload);
          EPI_NG::log::logMsg(
              EPI_NG::log::format("GET_HEAP_SIZE: returning: {}", heapSize),
              logEnabled);
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(payload);
          break;
        }
        case Commands::SET_HEAP_SIZE: {
          Size payloadObj;
          payloadObj.ParseFromString(request.payload());
          heapSize = payloadObj.size();
          EPI_NG::log::logMsg(
              EPI_NG::log::format("SET_HEAP_SIZE: received heapSize: {}",
                                  heapSize),
              logEnabled);
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::LOAD_BINARY_IMPL: {
          BinaryImpl payloadObj;
          payloadObj.ParseFromString(request.payload());
          response = loadBinaryImpl(payloadObj);
          break;
        }
        case Commands::ALLOCATE: {
          Allocation payloadObj;
          payloadObj.ParseFromString(request.payload());
          payloadObj.set_ptr(reinterpret_cast<uint64_t>(
              allocate(payloadObj.size(), payloadObj.kind())));
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(serialize(payloadObj));
          break;
        }
        case Commands::FREE: {
          Allocation payloadObj;
          payloadObj.ParseFromString(request.payload());
          free(payloadObj.ptr(), payloadObj.kind());
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::SHOULD_SETUP_DEVICE_ENVIRONMENT:
          response.set_response(Responses::Bool::FALSE);
          break;
        case Commands::DATA_LOCK_IMPL: {
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(
              request
                  .payload()); // Send back the same pointer. This is a no-op.
          break;
        }
        case Commands::DATA_UNLOCK_IMPL: {
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::GET_GLOBAL_METADATA: {
          BinaryEntry payloadObj;
          payloadObj.ParseFromString(request.payload());
          response = lookupEntry(payloadObj.name());
          break;
        }
        case Commands::DATA_SUBMIT: {
          DataWithAddress payloadObj;
          payloadObj.ParseFromString(request.payload());
          std::memcpy(reinterpret_cast<void *>(payloadObj.address()),
                      payloadObj.data().c_str(), payloadObj.data().length());
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::DATA_RETRIEVE: {
          DataWithAddress payloadObj;
          payloadObj.ParseFromString(request.payload());
          char *buffer = new char[payloadObj.size()];
          std::memcpy(buffer, reinterpret_cast<void *>(payloadObj.address()),
                      payloadObj.size());
          std::string bufferStr(buffer, payloadObj.size());
          delete[] buffer;
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(bufferStr);
          break;
        }
        case Commands::GET_DEFAULT_NUM_THREADS: {
          Size payloadObj;
          payloadObj.set_size(2);
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(serialize(payloadObj));
          break;
        }
        case Commands::GET_MAX_NUM_THREADS: {
          Size payloadObj;
          payloadObj.set_size(8);
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(serialize(payloadObj));
          break;
        }
        case Commands::GET_DEFAULT_NUM_BLOCKS: {
          Size payloadObj;
          payloadObj.set_size(1);
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(serialize(payloadObj));
          break;
        }
        case Commands::IS_PINNED_PTR: {
          response.set_response(Responses::Bool::FALSE);
          break;
        }
        case Commands::LAUNCH_IMPL: {
          CallData payloadObj;
          payloadObj.ParseFromString(request.payload());
          launchImpl(response, payloadObj);
          break;
        }
        case Commands::DATA_EXCHANGE_IMPL: {
          response.set_response(Responses::Generic::ERROR);
          response.set_message("dataExchangeImpl not supported");
          break;
        }
        case Commands::SYNCHRONIZE_IMPL: {
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::QUERY_ASYNC_IMPL: {
          response.set_response(Responses::Generic::SUCCESS);
          break;
        }
        case Commands::INIT_ASYNC_INFO_IMPL: {
          response.set_response(Responses::Generic::ERROR);
          response.set_message("initAsyncInfoImpl not supported");
          break;
        }
        case Commands::INIT_DEVICE_INFO_IMPL: {
          response.set_response(Responses::Generic::ERROR);
          response.set_message("initDeviceInfoImpl not supported");
          break;
        }
        case Commands::OBTAIN_INFO_IMPL: {
          InfoData infoData;
          createInfoEntry(infoData.add_entries(), "Device Type",
                          "Generic-elf-64bit\n", "");
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(serialize(infoData));
          break;
        }
        case Commands::GET_GRID_VALUES: {
          GVResp gvresp;
          gvresp.set_slot_size(1);
          gvresp.set_warp_size(1);
          gvresp.set_max_teams(1);
          gvresp.set_simple_buffer_size(1);
          gvresp.set_max_wg_size(1);
          gvresp.set_default_wg_size(1);
          response.set_response(Responses::Generic::SUCCESS);
          response.set_message(serialize(gvresp));
          break;
        }
        default:
          EPI_NG::log::logMsg("Child new UNKNOWN command!!", logEnabled);
          response.set_response(Responses::Generic::ERROR);
          response.set_message("Unknown command issued");
        }

        // Serialize to string
        response.SerializeToString(&buffer);
        // Send the string
        comm.write(buffer);
      }
    }
  } catch (WriteException e) {
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "Error while writing to the socket: {}. Terminating child "
            "process {}.",
            e.what(), pid),
        logEnabled);
  } catch (ReadException e) {
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "Error while reading from the socket: {}. Terminating child "
            "process {}.",
            e.what(), pid),
        logEnabled);
  } catch (ConnectionClosedException e) {
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "Connection to the client closed. Terminating child process {}.",
            pid),
        logEnabled);
  }
  EPI_NG::log::logMsg(EPI_NG::log::format("Child {} finishing.", pid),
                      logEnabled);
};

void ProtobufServerProcess::free(uint64_t ptr, uint32_t kind) {
  switch (kind) {
  case AllocateKind::DEFAULT:
  case AllocateKind::DEVICE:
  case AllocateKind::DEVICE_NON_BLOCKING:
  case AllocateKind::HOST:
  case AllocateKind::SHARED:
    std::free(reinterpret_cast<void *>(ptr));
    return;
  default:
    EPI_NG::log::logError(EPI_NG::log::format(
        "[ProtobufServerProcess::free] Unimplemented free kind: {}. "
        "Number {}. "
        "Equivalent LLVM enum value name: {}. Using std::free().",
        AllocateKind::kindName(kind), kind,
        AllocateKind::kindLLVMEquivalentName(kind)));

    std::free(reinterpret_cast<void *>(ptr));
    return;
  }
}

void *ProtobufServerProcess::allocate(uint64_t size, uint32_t kind) {
  switch (kind) {
  case AllocateKind::DEFAULT:
  case AllocateKind::DEVICE:
  case AllocateKind::HOST:
  case AllocateKind::SHARED: {
    void *allocated = size == 0 ? nullptr : std::malloc(size);
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "[ProtobufServerProcess::allocate] Allocated {} bytes at 0x{}",
            size, EPI_NG::log::showHex(allocated)),
        logEnabled);
    return allocated;
  }
  default:
    EPI_NG::log::logError(EPI_NG::log::format(
        "[ProtobufServerProcess::allocate] Unimplemented "
        "allocation kind: {}. Number {}. Equivalent LLVM enum "
        "value name: {}. Returning nullptr.",
        AllocateKind::kindName(kind), kind,
        AllocateKind::kindLLVMEquivalentName(kind)));
    return nullptr;
  }
}

Response ProtobufServerProcess::loadBinaryImpl(BinaryImpl binaryImpl) {
  // Create a temporary file.
  char TmpFileName[] = "/tmp/tmpfile_XXXXXX";
  int TmpFileFd = mkstemp(TmpFileName);
  if (TmpFileFd == -1) {
    Response response;
    response.set_response(Responses::Generic::ERROR);
    response.set_message("Failed to create tmpfile for loading target image");
    return response;
  }

  // Open the temporary file.
  FILE *TmpFile = fdopen(TmpFileFd, "wb\n");
  if (!TmpFile) {
    Response response;
    std::stringstream message;
    message << "Failed to open tmpfile " << TmpFileName
            << " for loading target image";
    response.set_response(Responses::Generic::ERROR);
    response.set_message(message.str());
    return response;
  }

  // Write the image into the temporary file.
  size_t Written = fwrite(binaryImpl.image().c_str(),
                          binaryImpl.image().length(), 1, TmpFile);
  if (Written != 1) {
    Response response;
    std::stringstream message;
    message << "Failed to write target image to tmpfile " << TmpFileName;
    response.set_response(Responses::Generic::ERROR);
    response.set_message(message.str());
    return response;
  }

  // Close the temporary file.
  int Ret = fclose(TmpFile);
  if (Ret) {
    Response response;
    std::stringstream message;
    message << "Failed to close tmpfile " << TmpFileName
            << " with the target image";
    response.set_response(Responses::Generic::ERROR);
    response.set_message(message.str());
    return response;
  }

  EPI_NG::log::logMsg(
      "[ProtobufServerProcess::loadBinaryImpl] Done writing image to disk.",
      logEnabled);

  dynlib = ::dlopen(TmpFileName, RTLD_LAZY | RTLD_GLOBAL);

  if (!dynlib) {
    Response response;
    std::string message(::dlerror());
    response.set_response(Responses::Generic::ERROR);
    response.set_message(message);
    return response;
  }

  EPI_NG::log::logMsg("[ProtobufServerProcess::loadBinaryImpl] Image loaded.",
                      logEnabled);

  entryMap.clear();

  EPI_NG::log::logMsg(
      EPI_NG::log::format(
          "[ProtobufServerProcess::loadBinaryImpl] Saving {} entries.",
          binaryImpl.entries_size()),
      logEnabled);

  for (int entryNumber = 0; entryNumber < binaryImpl.entries_size();
       entryNumber++) {
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "[ProtobufServerProcess::loadBinaryImpl] Saving entry {} "
            "with address 0x{}.",
            binaryImpl.entries(entryNumber).name(),
            EPI_NG::log::showHex(binaryImpl.entries(entryNumber).addr())),
        logEnabled);
    BinaryEntry entry = binaryImpl.entries(entryNumber);
    entryMap.insert({entry.name(), entry});
  }

  Response response;
  response.set_response(Responses::Generic::SUCCESS);
  response.set_message("");
  return response;
}

Response ProtobufServerProcess::lookupEntry(std::string entryName) {
  EPI_NG::log::logMsg(
      EPI_NG::log::format(
          "[ProtobufServerProcess::lookupEntry] Looking for entry with "
          "name {}...",
          entryName),
      logEnabled);
  void *symAddress = dlsym(dynlib, entryName.c_str());

  if (symAddress != NULL) {
    EPI_NG::log::logMsg(EPI_NG::log::format("  Found. Address 0x{}",
                                            EPI_NG::log::showHex(symAddress)),
                        logEnabled);
    BinaryEntry entry;
    entry.set_addr(reinterpret_cast<uint64_t>(symAddress));
    entry.set_name(entryName);
    Response response;
    response.set_response(Responses::Generic::SUCCESS);
    response.set_message(serialize(entry));
    return response;
  } else {
    EPI_NG::log::logMsg("Not found.", logEnabled);
    Response response;
    std::stringstream message;
    message << "Failed to load global '" << entryName << "'. Error: " << dlerror()
            << ".";
    response.set_response(Responses::Generic::ERROR);
    response.set_message(message.str());
    return response;
  }
}

void ProtobufServerProcess::launchImpl(Response &response, CallData callData) {
  uint64_t num_args = callData.num_args();

  if (num_args != callData.arg_ptrs_size()) {
    std::stringstream sstring;
    sstring << "Error in number of arguments passed. Number declared: "
            << num_args
            << ", actual number passed: " << callData.arg_ptrs_size() << ".";
    response.set_message(sstring.str());
    response.set_response(Responses::Generic::ERROR);
    return;
  }

  std::vector<ffi_type *> ArgTypesPtr(num_args, &ffi_type_pointer);
  // ffi_type **ArgTypesPtr = new ffi_type*[num_args];
  // for (uint64_t i = 0; i < num_args; i++) ArgTypesPtr[i] = &ffi_type_pointer;

  // Prepare the cif structure before running the kernel function.
  ffi_cif Cif;
  ffi_status Status = ffi_prep_cif(&Cif, FFI_DEFAULT_ABI, num_args,
                                   &ffi_type_void, ArgTypesPtr.data());
  if (Status != FFI_OK) {
    std::stringstream sstring;
    sstring << "Error in ffi_prep_cif: " << Status;
    response.set_message(sstring.str());
    response.set_response(Responses::Generic::ERROR);
    return;
  }

  std::vector<void *> Args(num_args);
  std::vector<void *> ArgsStorage(num_args);
  for (uint64_t i = 0; i < num_args; i++) {
    ArgsStorage[i] = reinterpret_cast<void *>(callData.arg_ptrs(i));
    Args[i] = &ArgsStorage[i];
  }

  // Call the kernel function through libffi.
  long Return;
  ffi_call(&Cif, reinterpret_cast<void (*)()>(callData.start_address()),
           &Return, Args.data());

  response.set_response(Responses::Generic::SUCCESS);
}

int ProtobufServerProcess::getTripleArch() {

#if defined(__x86_64__)
  return Responses::GetTripleArch::x86_64;
#elif defined(__aarch64__)
  return Responses::GetTripleArch::aarch64;
#elif defined(__riscv)
  return Responses::GetTripleArch::riscv64;
#else
  return Responses::GetTripleArch::unknown;
#endif
}

int ProtobufServerProcess::getMagicElfBits() {

#if defined(__x86_64__)
  return Responses::GetMagicElfBits::x86;
#elif defined(__aarch64__)
  return Responses::GetMagicElfBits::aarch64;
#elif defined(__riscv)
  return Responses::GetMagicElfBits::riscv;
#else
  return Responses::GetMagicElfBits::unknown;
#endif
}
