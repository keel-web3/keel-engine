// Two modules use one ship type. The output has one copy of its code. PAIR includes both; otherwise alpha alone.
#include <cstdio>
#ifdef PAIR
#include "pair.hpp"
int main() { printf("%d\n", space::pair::guns(7)); }
#else
#include "alpha.hpp"
int main() { printf("%d\n", space::alpha::guns(7)); }
#endif
