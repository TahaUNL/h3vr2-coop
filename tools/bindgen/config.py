"""What is generated and under which names. The only file to touch when something is wanted that is not
there yet."""
import re

# Assemblies whose types are only generated where another type needs them (as a base class, by value).
ON_DEMAND = re.compile(
    r'^(System\.(Xml|Data|Drawing|Configuration|Runtime\.Serialization|ServiceModel|Net\.Http|IO\.Compression|Numerics)'
    r'|Mono\.Security|Meta\.|Sirenix\.|BrewedInk\.|Oculus\.VR|Unity\.(Burst|MemoryProfiler|UnifiedRayTracing|Serialization|Scenes'
    r'|RenderPipelines?\.|Entities\.(Graphics|Hybrid)|Deformations|Profiling|XR\.OpenXR|XR\.Interaction\.Toolkit|XR\.CoreUtils'
    r'|XR\.Management|InputSystem\.ForUI|InternalAPI)|UnityEngine\.(UIElements|TextCore|Properties|HierarchyCore|Accessibility'
    r'|AdaptivePerformance|AndroidJNI|IMGUI|InputForUI|Physics2D|SpriteShape|Tilemap|Grid|Terrain|Subsystems|UnityAnalytics'
    r'|UnityConsent|UnityWebRequest|VR|Multiplayer|ContentLoad)|TechniePhysicsCreator|FMODUnityResonance|atmoky|BallisticTesting|__Generated'
    r'|BrainCloud|.*\.(Meta|Platform)\.dll$)')

# Who gets the short name when types of different namespaces have the same one: the first match wins, the
# others are called Namespace_Name.
NAME_PRIORITY = [re.compile(p) for p in (
    r'^Footlong(\..*)?\.dll$', r'^FootlongAI\.dll$', r'^Assembly-CSharp\.dll$', r'^UnityEngine\.CoreModule\.dll$',
    r'^UnityEngine\.(Physics|UI|Animation|Audio|ParticleSystem|AI)(Module)?\.dll$', r'^Unity\.TextMeshPro\.dll$',
    r'^UnityEngine\.', r'^FMODUnity', r'^Unity\.(Entities|Collections|Mathematics|Transforms)\.dll$', r'^Newtonsoft', r'^Unity\.',
    r'^System|^mscorlib', r'')]

# Types that src/il2 or src/base define. `*` marks reference types.
KNOWN = {
    'System.Object': 'il2::Object*', 'System.String': 'il2::String*', 'System.Type': 'il2::SystemType*',
    'System.Delegate': 'il2::Delegate*', 'System.MulticastDelegate': 'il2::MulticastDelegate*', 'System.Action': 'il2::Action<>*',
    'UnityEngine.Events.UnityAction': 'il2::UnityAction<>*', 'System.Array': 'il2::Object*', 'System.ValueType': 'il2::Object*',
    'System.Enum': 'il2::Object*', 'System.IntPtr': 'void*', 'System.UIntPtr': 'void*',
    'UnityEngine.Vector2': 'coop::Vec2', 'UnityEngine.Vector3': 'coop::Vec3', 'UnityEngine.Vector4': 'coop::Vec4',
    'UnityEngine.Quaternion': 'coop::Quat', 'UnityEngine.Color': 'coop::Color',
}
KNOWN_GENERIC = {
    'System.Collections.Generic.List`1': 'il2::List*', 'System.Collections.Generic.Dictionary`2': 'il2::Dictionary*',
    'System.Collections.Generic.HashSet`1': 'il2::HashSet*', 'System.Nullable`1': 'il2::Nullable',
    'System.Collections.Generic.KeyValuePair`2': 'il2::KeyValuePair',
    **{f'System.Action`{n}': 'il2::Action*' for n in range(1, 9)},
    **{f'System.Func`{n}': 'il2::Func*' for n in range(1, 10)},
    **{f'UnityEngine.Events.UnityAction`{n}': 'il2::UnityAction*' for n in range(1, 5)},
    **{f'System.ValueTuple`{n}': 'il2::ValueTuple' for n in range(1, 8)},
}

# Own names for single types.
RENAMED = {'UnityEngine.Object': 'UnityObject'}
