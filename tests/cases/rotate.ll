; Входы PHI на обратном ребре образуют цикл из трёх регистров
target datalayout = "e-p:32:32"

declare i32 @d2_sys(i32, i32)

define i32 @main() {
entry:
  %n = call i32 @d2_sys(i32 3, i32 0)
  br label %loop

loop:
  %a = phi i32 [1, %entry], [%b, %loop]
  %b = phi i32 [2, %entry], [%c, %loop]
  %c = phi i32 [3, %entry], [%a, %loop]
  %i = phi i32 [0, %entry], [%next, %loop]
  %next = add i32 %i, 1
  %again = icmp ult i32 %i, %n
  br i1 %again, label %loop, label %exit

exit:
  %x = mul i32 %a, 100
  %y = mul i32 %b, 10
  %xy = add i32 %x, %y
  %z = add i32 %xy, %c
  ; Проверяем дерево переходов через ноль и два пути к одному PHI
  %key = sub i32 %n, 2
  switch i32 %key, label %other [i32 -2, label %end
                                 i32 3, label %other
                                 i32 1, label %other
                                 i32 5, label %end
                                 i32 0, label %other
                                 i32 7, label %unused
                                 i32 -3, label %unused
                                 i32 -2147483648, label %unused
                                 i32 2147483647, label %unused
                                 i32 100, label %unused]
unused:
  ret i32 -1
other:
  %v = add i32 %z, 1000
  br label %end
end:
  %r = phi i32 [%z, %exit], [%z, %exit], [%v, %other]
  ret i32 %r
}
