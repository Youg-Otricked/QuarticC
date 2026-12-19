void types_eq<T, V>() {
    comptime if (T != V) {
        `compile_error("concept expected equal types (got ");
        `compile_error(T, true); // type 1
        `compile_error(", expected ", true);
        `compile_error(V, true); // type 2
        `compile_error(".)", true);
    }
}
concept AddableAsInt {
    all_of(Proving p) {
        types_eq<typeof (p + p), int>();
    }
}
int proves AddableAsInt;
float proves AddableAsInt;
