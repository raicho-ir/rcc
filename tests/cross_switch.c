static int f(unsigned k) { switch (k) {
 case 0: return 5; case 1: return 7; case 2: return 11; case 3: return 13; case 4: return 17; case 5: return 19; case 6: return 23;
 case 7: return 29; case 9: return 31; case 100: return 37; case 101: return 41; case 4000000000u: return 43; case 12: return 47; case 13: return 53;
 default: return -1; } }
static int g(int k) { switch (k) { case -5: return 1; case -1: return 2; case 0: return 3; case 7: return 4; case 8: return 5; case 20: return 6; case 21: return 7; default: return 0; } }
int main(void) {
  unsigned t[] = {0,1,2,3,4,5,6,7,8,9,12,13,14,100,101,102,4000000000u,4000000001u};
  int want[] = {5,7,11,13,17,19,23,29,-1,31,47,53,-1,37,41,-1,43,-1}, i, r = 0;
  for (i = 0; i < 18; i++) if (f(t[i]) != want[i]) r |= 1;
  if (g(-5) != 1 || g(-1) != 2 || g(0) != 3 || g(7) != 4 || g(8) != 5 || g(20) != 6 || g(21) != 7 || g(-2) != 0 || g(99) != 0) r |= 2;
  return r;
}
