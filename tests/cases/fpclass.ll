; Входы +0, -0, -Inf, +Inf, +1, -1, минимальное субнормальное, NaN
target datalayout = "e-p:32:32"

declare i32 @d2_sys(i32, i32)
declare i1 @llvm.is.fpclass.f32(float, i32 immarg)
declare i1 @llvm.is.fpclass.f64(double, i32 immarg)
@words = constant [8 x i32] [i32 0, i32 -2147483648, i32 -8388608, i32 2139095040,
                             i32 1065353216, i32 -1082130432, i32 1, i32 2143289344]
@pairs = constant [8 x double] [double 0.0, double -0.0, double 0xFFF0000000000000,
                                double 0x7FF0000000000000, double 1.0, double -1.0,
                                double 0x0000000000000001, double 0x7FF8000000000000]

define i32 @main() {
  %key = call i32 @d2_sys(i32 3, i32 0)
  %p = getelementptr [8 x i32], ptr @words, i32 0, i32 %key
  %q = getelementptr [8 x double], ptr @pairs, i32 0, i32 %key
  %x = load volatile float, ptr %p
  %y = load volatile double, ptr %q
  %nz = call i1 @llvm.is.fpclass.f32(float %x, i32 32)
  %inf = call i1 @llvm.is.fpclass.f32(float %x, i32 516)
  %tiny = call i1 @llvm.is.fpclass.f64(double %y, i32 144)
  %pos = call i1 @llvm.is.fpclass.f64(double %y, i32 960)
  %nan = call i1 @llvm.is.fpclass.f64(double %y, i32 3)
  %a = select i1 %nz, i32 1, i32 0
  %b = select i1 %inf, i32 2, i32 0
  %c = select i1 %tiny, i32 4, i32 0
  %d = select i1 %pos, i32 8, i32 0
  %e = select i1 %nan, i32 16, i32 0
  %ab = or i32 %a, %b
  %cd = or i32 %c, %d
  %abcd = or i32 %ab, %cd
  %result = or i32 %abcd, %e
  ret i32 %result
}
