// N4's gate: each number rule melt keeps, turned off in turn. Its self-check has to catch each, with no other test: [rule, find, replace].
export default [
  ['promotion', 'Val promote(const Val& v) { return narrow_int(v.type) ? as(v, "i32") : v; }', 'Val promote(const Val& v) { return v; }'],
  ['long literal', 'if (longs == 0 && !is_unsigned && value < two31) type = "flexi";', 'if (!is_unsigned && value < two31) type = "flexi";'],
  ['unsigned long literal', 'else if (longs == 0 && (is_unsigned || !plain_decimal) && value < two32) type = "u32";', 'else if ((is_unsigned || !plain_decimal) && value < two32) type = "u32";'],
  ['octal literal', 'text.size() > 1 && text[0] == \'0\' ? 8 : 10', '10'],
  ['char width', 'if (is_char) name = is_unsigned ? "uint8_t" : "int8_t";', 'if (is_char) name = is_unsigned ? "uint32_t" : "int32_t";'],
  ['short width', 'else if (is_short) name = is_unsigned ? "uint16_t" : "int16_t";', 'else if (is_short) name = is_unsigned ? "uint32_t" : "int32_t";'],
  ['long width', 'else if (longs > 0) name = is_unsigned ? "uint64_t" : "int64_t";', 'else if (longs > 0) name = is_unsigned ? "uint32_t" : "int32_t";'],
  ['count type', 'is_int(declared) ? declared : !limit.count.empty()', '!limit.count.empty()'],
  ['typed array read', 'if (f_.ts && is_number(elem) && elem != "f64") v = cast(v, "f64");', ''],
  ['literal sum in f64', 'if (f_.ts && a.known && b.known) {', 'if (false) {'],
  ['negative zero', 'if (f_.ts && v.known) return real_literal(-v.real);', ''],
  ['long count', 'is_int(limit.type) ? limit.type : f_.ts ? "i64" : "i32";', 'is_int(limit.type) ? limit.type : "i32";'],
]
