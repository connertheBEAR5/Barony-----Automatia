# Build | from source to executables

`CMakeLists.txt#add_executable` creates targets. `src/CMakeLists.txt#EDITOR_SOURCES` separates editor work from the simulation. CMake generates per-tree projects, MSBuild links Release and deploys runtime libraries beside binaries. Do not edit generated projects. The working Steam tree build-codex-master-steam holds generated barony.vcxproj and editor.vcxproj. Verify configuration in [status](../../STATUS.md) and ownership with atlas target. Preserve the working Steam tree. Do not mix other build caches, the asset installation or editor profiles with it.

[Build workflow](../../architecture/workflow.md) covers both platforms and tests. `tests/text_source_script_tests.cpp` runs independently of editor pointer input. Packaging and Linux remain unaccepted. Do not read installer scripts for a stair edit. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) EDITOR-02, PERF-01. Reviewed: a8b6c5817c0c9e0d
