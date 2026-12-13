# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

file(READ "${SHADER}" source)
string(REPLACE "cbuffer SPIRV_Cross_NumWorkgroups\n"
    "cbuffer SPIRV_Cross_NumWorkgroups : register(b1)\n" source "${source}")
file(WRITE "${SHADER}" "${source}")
