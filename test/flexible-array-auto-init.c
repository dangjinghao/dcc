// expected-error: non-static initialization of a flexible array member
struct Flex {
  int len;
  int data[];
};

int main(void) {
  struct Flex f = {1, {2}};
  return f.len;
}
