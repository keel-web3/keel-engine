// keel/js_number.hpp: js::number_text is JavaScript's own Number::toString, so it is String() here (-0 writes "0" in both).
export const number_text = (x) => String(x)
