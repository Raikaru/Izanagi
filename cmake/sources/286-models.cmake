# glTF model resources ([resource-model], docs/modding/models.md): the cooker (third_party/cgltf, with the
# LodePNG decoder 285-content-packs builds), its content-hash cache, the package handler and the one
# RenderWare adapter the model loader's override (overrides/0047b0c0.c) calls. All of it is host code
# under src/platform: its scratch memory and diagnostics are the host CRT's, its RenderWare objects come
# from the RW API (the guest heap).
target_sources(p4port PRIVATE
    src/platform/models/p4model_cook.c
    src/platform/models/p4model_cache.c
    src/platform/models/p4model_stream.c
    src/platform/models/p4model_build.c
    src/platform/models/p4model_effect.c
    src/platform/mods/mod_models_boot.c
    src/platform/mods/mod_effects_boot.c)
p4_register_package_boot_provider(p4_resources_models_boot_provider)
p4_register_package_boot_provider(p4_resources_effects_boot_provider)
# Borrowed animation sets ([resource-animation], docs/modding/animations.md): the RMD reader, the retarget, the kit blob and
# cache, the PS2 and Golden donors, the package handler and the run-time hooks the three mirror rows call.
target_sources(p4port PRIVATE
    src/platform/models/p4model_rmd.c
    src/platform/models/p4model_retarget.c
    src/platform/models/p4model_kit.c
    src/platform/models/p4model_donor.c
    src/platform/models/p4model_donor_golden.c
    src/platform/models/p4model_kit_rt.c
    src/platform/mods/mod_anim_boot.c)
p4_register_package_boot_provider(p4_resources_animations_boot_provider)
