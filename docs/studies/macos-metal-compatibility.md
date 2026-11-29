# دراسة توافق Metal — إصدارات Metal × إصدارات macOS × عائلات GPU

**التاريخ:** 2026-11-27 · **الحالة:** مرجع ملزم للـ feature gates

## 1. عائلات GPU وMetal
| Metal | iOS/iPadOS | macOS | الأجهزة (GPU family) |
|---|---|---|---|
| Metal 1 (أساسي) | iOS 8+ / A7 | macOS 10.11+ | Apple1–Apple4, Mac1/Mac2 (Intel/AMD GCN) |
| Metal 2 | iOS 11+ / A11 | macOS 10.13+ | Apple4+; Intel Skylake+ (Mac2); NVIDIA Kepler (macOS 10.13–11 فقط) |
| Metal 3 | iOS 16 / A14 (Apple7) | macOS 13+ على M1+ | Apple7+ فقط |
| Metal 4 | iOS/iPadOS/macOS 26 | macOS 26 | Apple7+ (برمجيات حديثة بالكامل) |

## 2. أجهزة Intel (المعضلة الأساسية)
- Intel HD 3000/4000 (Sandy/Ivy Bridge): Metal 1 فقط (macOS 10.11–10.15 قبل إيقاف الدعم).
- Intel HD 5000–Iris Pro (Haswell): Metal 1/2؛ لا Metal 3 أبدًا.
- Intel Iris Plus (Kaby Lake+): Metal 2؛ غير مشحون مع macOS 15+ على معظم الأجهزة رسميًا.
- NVIDIA Kepler: Metal 2 جزئيًا حتى macOS 11، **لا Metal على macOS 12+** وNVIDIA لا توفر تعريفات أحدث ⇒ على macOS 13+ (MSV) هذه الأجهزة **لا يمكنها تشغيل Ultra بمسرّع GPU** ⇒ Skia-CPU أو عدمه.

## 3. القواعد الملزمة في الكود
1. `MTLCreateSystemDefaultDevice` غير موجود ⇒ ميزة Metal = unavailable، لا تعطل (UCL يتعامل).
2. `supportsFamily: MTLGPUFamilyMac2 / Apple3 / Apple7` تُستعلم وقت التشغيل فقط؛ لا قرار بناء.
3. MetalFX (upscaling) = Metal 3 ⇒ gate على `metal_family >= 7` (Apple7) — على Mac2/Intel يعاد إلى FSR1/FSR2 أو bilinear.
4. ProMotion = 120Hz ⇒ gate: `[NSScreen maximumFramesPerSecond] > 60`.
5. macOS قديم (10.15/11/12) CANNOT run Dawn/WebGPU بثقة؛ UCL يعيد القرار عبر probe الفعلي (Vulkan غائب؛ Metal موجود لكن عائلة متدنية) ⇒ المسار = ANGLE-Metal (ES 2/3) أو Skia-CPU.

## 4. المصفوفة المعتمدة في Ultra (مقترحة)
| MSV | Metal المطلوب | WebGPU | ملاحظات |
|---|---|---|---|
| macOS 13 (Ventura) | Metal 2 (Mac2/Apple7) | عبر Dawn-Metal على Apple7 فقط | Intel Mac 2018+ يعمل بـ WebGL منخفض |
| macOS 14/15/26 | Metal 3/4 | نعم | المسار الموصى به |
| < 13 | — | لا | غير مدعوم (Legacy دراسة ADR-003) |

## 5. سحب الشهادات والتواقيع
لا علاقة بمستوى Metal؛ لكن notarization يتطلب macOS حديث على جهاز التوقيع فقط — لا يغيّر MSV.