/* Проверяем диагностический отказ для неизвестного внешнего вызова */
extern int missing(int x);
int main(void) {
    return missing(7);
}
