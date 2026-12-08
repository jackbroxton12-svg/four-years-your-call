/* Minimal main() for an STM32 project: no HAL and no clock setup are needed,
 * because the game only talks to the debugger through semihosting.
 * If your project already has a main(), delete this file and call
 * game_main() from your main() instead. */
extern void game_main(void);

int main(void)
{
    game_main();
    for (;;) { }            /* the player chose Quit: stop here */
}
