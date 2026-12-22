hello.d2: main.o sum.o
	$(LD) $^ -o $@
main.o: main.c sum.h
	$(CC) -c $< -o $@
sum.o: sum.c sum.h
	$(CC) -c $< -o $@
disk.img: disk.lst hello.d2
	mkdisk $< -o $@
