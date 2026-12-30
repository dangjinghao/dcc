// expected-error: invalid application of 'sizeof' to flexible array member
struct Flex {
  int len;
  int data[];
};

int main(void) {
  struct Flex f;
  return sizeof(f.data);
}
