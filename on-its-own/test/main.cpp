#include <stdio.h>

#include "check.h"

int main() {
  int failedCases = 0;
  for (const check::Case& c : check::cases()) {
    int before = check::failures();
    c.fn();
    bool ok = check::failures() == before;
    if (!ok) failedCases++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", c.name);
  }
  printf("\n%zu tests, %d failed\n", check::cases().size(), failedCases);
  return failedCases ? 1 : 0;
}
