#include "types.h"
#include "user.h"

int
main(int argc, char *argv[])
{
  if (argc > 1)
    printf(1, "poweroff: ignoring extra arguments\n");
  printf(1, "Shutting down...\n");
  poweroff();
  return 0; // not reached
}
