#!/usr/bin/env python3
"""Make LSPlant v5.1 work on Android 15 (API 35) ART.

On API 35 JitCodeCache::GarbageCollectCache was replaced by JitCodeCache::DoCollection.
v5.1 only knows the old name and aborts Init when it cannot hook it, so we add the
new stub and fall back to it (and continue if neither is present).
"""
import pathlib

p = pathlib.Path("lsplant/src/main/jni/art/runtime/jit/jit_code_cache.hpp")
s = p.read_text()

if "DoCollection" not in s:
    stub = '''    CREATE_MEM_HOOK_STUB_ENTRY("_ZN3art3jit12JitCodeCache12DoCollectionEPNS_6ThreadE", void,
                               DoCollection, (JitCodeCache * thiz, Thread * self), {
                                   auto movements = GetJitMovements();
                                   for (auto [target, backup] : movements) {
                                       MoveObsoleteMethod(thiz, target, backup);
                                   }
                                   backup(thiz, self);
                               });

public:'''
    s = s.replace("\npublic:", "\n" + stub, 1)

    old = '''        if (sdk_int >= __ANDROID_API_N__) [[likely]] {
            if (!HookSyms(handler, GarbageCollectCache)) [[unlikely]] {
                return false;
            }
        }'''
    new = '''        if (sdk_int >= __ANDROID_API_N__) [[likely]] {
            if (!HookSyms(handler, GarbageCollectCache) && !HookSyms(handler, DoCollection)) {
                LOGE("JIT cache collection symbol not found; continuing");
            }
        }'''
    if old not in s:
        raise SystemExit("jit_code_cache.hpp: Init block not found")
    s = s.replace(old, new, 1)
    p.write_text(s)
    print("patched jit_code_cache.hpp (DoCollection fallback)")
else:
    print("jit_code_cache.hpp already patched")
