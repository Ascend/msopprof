find_program(BISHENG_COMPILER bisheng)
if(NOT BISHENG_COMPILER)
    message(FATAL_ERROR "Compiler bisheng is not installed or not in PATH")
endif()

# setup toolchain for ccec_stub compiling
set(CMAKE_CXX_COMPILER bisheng)
set(CMAKE_LINKER llvm-ar)
set(CMAKE_CXX_LINK_FLAGS "")
set(CMAKE_CXX_FLAGS "")

# Reuse the Vector probe for the MIX section instead of compiling a generic target.
set(CCE_AICORE_ARCH_LIST
    "dav-c310-vec"
    "dav-920r1-vec"
)
set(MIX_AICORE_ARCH "dav-920r1")
set(MIX_PROBE_ARCH "dav-920r1-vec")

message(STATUS "msopprof dynamic warp timeline probes built for: ${CCE_AICORE_ARCH_LIST}")

file(GLOB_RECURSE DYNAMIC_PROBES_FILES *.cpp)

function(compile_cce_object CCE_AICORE_ARCH MSOPPROF_STUB_OBJECT MSOPPROF_STUB_FILES)
    set(MSOPPROF_COMPILE_FLAGS
        "-xcce -std=c++17 -O2 --cce-aicore-only --cce-aicore-arch=${CCE_AICORE_ARCH} \
         -mllvm -cce-aicore-record-overflow=false \
         -mllvm -cce-aicore-record-stack-size=false \
         -mllvm -cce-aicore-addr-transform \
         -fPIC -pthread -DBUILD_DYNAMIC_PROBE"
    )

    add_library(${MSOPPROF_STUB_OBJECT} OBJECT ${MSOPPROF_STUB_FILES})
    target_include_directories(${MSOPPROF_STUB_OBJECT} PUBLIC ${ROOT_DIR}/csrc/op_profiling)
    target_include_directories(${MSOPPROF_STUB_OBJECT} PUBLIC ${MSOPSCOMMON_DIR})
    target_include_directories(${MSOPPROF_STUB_OBJECT} PUBLIC ${MSOPT_THIRDPARTY_INCLUDE})
    set_target_properties(${MSOPPROF_STUB_OBJECT} PROPERTIES COMPILE_OPTIONS "")
    set_target_properties(${MSOPPROF_STUB_OBJECT} PROPERTIES COMPILE_FLAGS ${MSOPPROF_COMPILE_FLAGS})
endfunction()

function(link_cce_object_to_relocatable MERGED_OBJECT MSOPPROF_STUB_OBJECT)
    add_custom_command(
        OUTPUT ${MERGED_OBJECT}
        VERBATIM
        COMMENT "Build merged stub object ${MERGED_OBJECT} from msopprof warp timeline stub source files"
        DEPENDS ${MSOPPROF_STUB_OBJECT}
        COMMAND_EXPAND_LISTS
        COMMAND ld.lld -r $<TARGET_OBJECTS:${MSOPPROF_STUB_OBJECT}> -o ${MERGED_OBJECT}
    )
endfunction()

function(insert_section_to_object
    LAST_OBJECT NEXT_OBJECT
    SECTION_NAME SECTION_OBJECT)
    add_custom_command(
        OUTPUT ${NEXT_OBJECT}
        VERBATIM
        COMMENT "Insert section ${SECTION_NAME} to ${LAST_OBJECT}"
        DEPENDS ${LAST_OBJECT} ${SECTION_OBJECT}
        COMMAND llvm-objcopy --add-section ${SECTION_NAME}=${SECTION_OBJECT}
        --set-section-flags ${SECTION_NAME}=alloc,contents,readonly ${LAST_OBJECT}
        COMMAND cp ${LAST_OBJECT} ${NEXT_OBJECT}
    )
endfunction()

add_custom_command(
    OUTPUT dynamic_bind.cpp.o
    VERBATIM
    COMMENT "Extract object dynamic_bind.cpp.o from libdynamic_bind_warptimeline.a"
    DEPENDS dynamic_bind_warptimeline
    COMMAND ar -x $<TARGET_FILE:dynamic_bind_warptimeline>
)

list(GET CCE_AICORE_ARCH_LIST 0 LAST_AICORE_ARCH)
foreach(CCE_AICORE_ARCH ${CCE_AICORE_ARCH_LIST})
    set(MSOPPROF_STUB_OBJECT msopprof_warptimeline_probe_object_${CCE_AICORE_ARCH})
    set(MERGED_OBJECT ${MSOPPROF_STUB_OBJECT}_merged.o)

    set(LAST_OBJECT dynamic_bind_warptimeline_${LAST_AICORE_ARCH}.o)
    set(NEXT_OBJECT dynamic_bind_warptimeline_${CCE_AICORE_ARCH}.o)
    if(${CCE_AICORE_ARCH} STREQUAL ${LAST_AICORE_ARCH})
        set(LAST_OBJECT dynamic_bind.cpp.o)
    endif()
    compile_cce_object(${CCE_AICORE_ARCH} ${MSOPPROF_STUB_OBJECT} "${DYNAMIC_PROBES_FILES}")
    link_cce_object_to_relocatable(${MERGED_OBJECT} ${MSOPPROF_STUB_OBJECT})
    insert_section_to_object(
      ${LAST_OBJECT} ${NEXT_OBJECT}
      .${CCE_AICORE_ARCH} ${MERGED_OBJECT}
    )

    set(LAST_AICORE_ARCH ${CCE_AICORE_ARCH})
endforeach()

set(MIX_PROBE_OBJECT msopprof_warptimeline_probe_object_${MIX_PROBE_ARCH}_merged.o)
set(LAST_OBJECT dynamic_bind_warptimeline_${MIX_PROBE_ARCH}.o)
set(NEXT_OBJECT dynamic_bind_warptimeline_${MIX_AICORE_ARCH}.o)
insert_section_to_object(
    ${LAST_OBJECT} ${NEXT_OBJECT}
    .${MIX_AICORE_ARCH} ${MIX_PROBE_OBJECT}
)
set(LAST_AICORE_ARCH ${MIX_AICORE_ARCH})

add_custom_command(
    OUTPUT libprofplugin_warptimeline.so
    VERBATIM
    COMMENT "Link libprofplugin_warptimeline.so"
    DEPENDS msbit dynamic_bind_warptimeline_${LAST_AICORE_ARCH}.o
    COMMAND g++ -shared -fPIC -Wl,-z,relro,-z,now -s -o libprofplugin_warptimeline.so
    dynamic_bind_warptimeline_${LAST_AICORE_ARCH}.o -static-libstdc++ $<TARGET_FILE:msbit>
)

add_custom_target(profplugin_warptimeline ALL DEPENDS libprofplugin_warptimeline.so)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/libprofplugin_warptimeline.so DESTINATION lib64)
