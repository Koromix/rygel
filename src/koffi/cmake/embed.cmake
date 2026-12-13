# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

function(embed_file TARGET SOURCE SYMBOL)
    set(destfile "${CMAKE_CURRENT_BINARY_DIR}/Embed/${SYMBOL}.h")

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SOURCE}")

    file(READ "${SOURCE}" hexadata HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1, " carray "${hexadata}")

    file(WRITE "${destfile}"
        "#pragma once\n"
        "#include <stdint.h>\n"
        "static const uint8_t ${SYMBOL}[] = { ${carray} };\n"
    )

    target_include_directories(${TARGET} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Embed")
endfunction()
