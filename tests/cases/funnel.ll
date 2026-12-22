; Двойные сдвиги LLVM. Последняя ветвь пытается вызвать отсутствующий драйвер
target datalayout = "e-p:32:32"

declare i32 @d2_sys(i32, i32)
declare i32 @llvm.fshl.i32(i32, i32, i32)
declare i16 @llvm.fshr.i16(i16, i16, i16)
@optional = global ptr null

define i32 @main() {
entry:
  %n = call i32 @d2_sys(i32 3, i32 0)
  %missing = icmp eq i32 %n, 7
  br i1 %missing, label %driver, label %shifts
driver:
  %ptr = load volatile ptr, ptr @optional
  call void %ptr(i32 7, double 1.0, i32 9)
  ret i32 -1
shifts:
  %k = mul i32 %n, 8
  %half = trunc i32 %k to i16
  %a = call i32 @llvm.fshl.i32(i32 305419896, i32 591751049, i32 %k)
  %b = call i16 @llvm.fshr.i16(i16 48879, i16 4660, i16 %half)
  %wide = zext i16 %b to i32
  %result = xor i32 %a, %wide
  ret i32 %result
}
