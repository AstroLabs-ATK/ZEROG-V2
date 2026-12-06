# zerog_vita_sce_headroom(<target> <bytes>)
#
# vita-elf-create appends the module's SCE data (module info, import/export tables; 2740 bytes
# for zerog_m1) directly after the end of the first LOAD segment (code + rodata). The SDK's default
# linker script starts the data segment at the next 64 KiB boundary after the code, so when the code
# happens to end fewer than that many bytes before a boundary, vita-elf-create fails with
#   "Cannot allocate N bytes for SCE data at end of segment 0; segment 1 overlaps"
# Measured in CI for zerog_m1: code ends at 0x8103f6ec, data starts at 0x81040000, a 2324-byte gap.
#
# This writes a copy of the SDK's own default linker script (taken from `ld --verbose` at configure
# time) with one line changed, so the data segment starts at the first 64 KiB boundary at least
# <bytes> past the end of the code, and links <target> with it. Only virtual address space is
# reserved; the file does not grow. Stops with an error if the expected line is not in the script.
function(zerog_vita_sce_headroom target bytes)
  set(ld "$ENV{VITASDK}/bin/arm-vita-eabi-ld")
  execute_process(COMMAND "${ld}" --verbose OUTPUT_VARIABLE out RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "zerog_vita_sce_headroom: '${ld} --verbose' failed (${rc})")
  endif()
  # The script sits between two lines of '=' characters.
  set(bar "==========")
  string(FIND "${out}" "${bar}" a)
  string(FIND "${out}" "\n${bar}" b REVERSE)
  if(a LESS 0 OR b LESS_EQUAL a)
    message(FATAL_ERROR "zerog_vita_sce_headroom: could not find the default script in ld --verbose output")
  endif()
  string(SUBSTRING "${out}" ${a} -1 tail)
  string(FIND "${tail}" "\n" nl)
  math(EXPR start "${a} + ${nl} + 1")
  math(EXPR len "${b} - ${start}")
  string(SUBSTRING "${out}" ${start} ${len} script)

  set(old ". = ALIGN(0x10000);")
  string(FIND "${script}" "${old}" first)
  string(FIND "${script}" "${old}" last REVERSE)
  if(first LESS 0 OR NOT first EQUAL last)
    message(FATAL_ERROR "zerog_vita_sce_headroom: expected exactly one '${old}' in the default linker script")
  endif()
  string(REPLACE "${old}" ". = ALIGN(. + ${bytes}, 0x10000);" script "${script}")

  set(path "${CMAKE_CURRENT_BINARY_DIR}/${target}_sce_headroom.ld")
  file(WRITE "${path}" "${script}")
  target_link_options(${target} PRIVATE "-T${path}")
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${path}")
  message(STATUS "${target}: data segment starts >= ${bytes} bytes after code (${path})")
endfunction()
