/* inline.c - c90 1.15 takes inline, __inline and __inline__ in C, as TI's cl6x does (the user's U-Boot SPI flash
   driver, 2026-12-14): the line that stopped with "this declaration has no type", with a plain container_of */
#include <stdio.h>
#include <stddef.h>

#define container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))

struct spi_flash { const char *name; unsigned size; };
struct winbond_spi_flash { int id; struct spi_flash flash; };

static inline struct winbond_spi_flash *to_winbond_spi_flash(struct spi_flash *flash) { return container_of(flash, struct winbond_spi_flash, flash); }
static __inline int twice(int x) { return 2 * x; }
__inline__ static int thrice(int x) { return 3 * x; }

int main(void)
{
    struct winbond_spi_flash w;
    w.id = 7;
    w.flash.name = "W25Q64";
    printf("%d %s %d %d\n", to_winbond_spi_flash(&w.flash)->id, to_winbond_spi_flash(&w.flash)->flash.name, twice(4), thrice(5));
    return 0;
}
