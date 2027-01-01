// A local label address must not create blocks in an omitted inline body.
inline int omitted(void) {
  static void *const target = &&done;
  goto *target;
done:
  return 1;
}

__attribute__((always_inline)) inline int always_omitted(void) {
  static void *const target = &&done;
  goto *target;
done:
  return 3;
}

inline int retained(void) {
  static void *const target = &&done;
  goto *target;
done:
  return 2;
}
extern int retained(void);

int main(void) { return retained() != 2; }
