# SPDX-License-Identifier: LGPL-2.1-or-later
# Integration changes to upstream 4.1.8, 2026-12-02. Confined to the extracted build tree.
function(substitute file anchor replacement)
  file(READ "${file}" content)
  string(FIND "${content}" "${replacement}" already)
  if(already GREATER_EQUAL 0)
    return()
  endif()
  string(FIND "${content}" "${anchor}" pos)
  if(pos LESS 0)
    message(FATAL_ERROR "projectM 4.1.8 integration anchor missing in ${file}: ${anchor}")
  endif()
  string(REPLACE "${anchor}" "${replacement}" content "${content}")
  file(WRITE "${file}" "${content}")
endfunction()
set(clock src/libprojectM/TimeKeeper.cpp)
substitute("${clock}" "#include <random>" "#include <random>\nextern double ZpProjectMFrameSeconds() noexcept;")
substitute("${clock}" "auto currentTime = std::chrono::high_resolution_clock::now();" "// Use the current DirectShow frame timestamp.")
substitute("${clock}" "double currentFrameTime = std::chrono::duration<double>(currentTime - m_startTime).count();" "double currentFrameTime = ZpProjectMFrameSeconds();")
set(renderer src/libprojectM/ProjectM.cpp)
substitute("${renderer}" "#include \"ProjectM.hpp\"" "#include \"ProjectM.hpp\"\nextern unsigned ZpProjectMOutputFbo() noexcept;")
substitute("${renderer}" "glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);" "glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ZpProjectMOutputFbo());")
# MilkDrop shaders can use HLSL tanh() for highlight compression. GLSL 3.30
# already provides each float/vector overload; only the HLSL signature is missing.
substitute("vendor/hlslparser/src/HLSLParser.cpp" "INTRINSIC_FLOAT1_FUNCTION( \"tan\" ),"
    "INTRINSIC_FLOAT1_FUNCTION( \"tan\" ),\n        INTRINSIC_FLOAT1_FUNCTION( \"tanh\" ),")
