# S.A.M. | content and scripts

With SAM_FRAMEWORK_ENABLED, `src/sam/framework/sam_logger.hpp#SAM_FRAMEWORK_VERSION` advertises 3.15.0. Consult `src/sam/sam_content_catalog.cpp#SAMContentCatalog::rebuild` for definitions and stable IDs, `src/sam/sam_runtime_id_allocator.hpp` for numeric allocation. Catalog lifetime is not save lifetime. Keep the namespaced identity on disk. Do not cap custom content at the built-in count.

For scripted movement see `src/sam/framework/sam_mp_input.hpp#sam_hold_input`, `src/sam/framework/sam_js_runtime.cpp#sam_release_input` and [controls](input.md). Holds belong to the playing machine and must end. No need to inspect bundled language implementations.

[Earlier controls](../../SAM_MODDING.md) and `tests/sam_framework_refresh_tests.cpp` do not prove third-party compatibility. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) SAM-01 requires provenance before comparing a proposed 1.11 package. Reviewed: 769d2177102e673e
