boot.img: disk.lst kernel.d2
	mkdisk disk.lst -o $@
kernel.d2: main.c
	$(CC) $< -o $@ -nostdlib --ram 131072 --stack 16384
