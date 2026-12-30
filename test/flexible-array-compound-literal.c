// expected-error: initialization of flexible array member in a compound literal
struct Flex {
  int len;
  int data[];
};

int main(void) {
  struct Flex *p = &(struct Flex){1, {2}};
  return p->len;
}
