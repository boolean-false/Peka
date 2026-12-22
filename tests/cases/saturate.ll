; От -Inf до NaN. У float и double разные пределы результата
target datalayout = "e-p:32:32"

declare i32 @d2_sys(i32, i32)
declare i8 @llvm.fptosi.sat.i8.f32(float)
declare i32 @llvm.fptoui.sat.i32.f64(double)
@values = constant [8 x i32] [i32 -8388608, i32 -998653952, i32 -1051983872, i32 1083441152,
                           i32 1124073472, i32 1328730206, i32 2139095040, i32 2143289344]

define i32 @main() {
  %key = call i32 @d2_sys(i32 3, i32 0)
  %ptr = getelementptr [8 x i32], ptr @values, i32 0, i32 %key
  %x = load volatile float, ptr %ptr
  %s = call i8 @llvm.fptosi.sat.i8.f32(float %x)
  %a = sext i8 %s to i32
  %d = fpext float %x to double
  %b = call i32 @llvm.fptoui.sat.i32.f64(double %d)
  %result = xor i32 %a, %b
  ret i32 %result
}
