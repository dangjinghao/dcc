// expected-error: field has incomplete type
enum E;
struct S {
  enum E value;
};
