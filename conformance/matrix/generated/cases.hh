#pragma once

#include <iostream>
#include <string_view>

#include "bson_document_with_binary_and_null/case.hh"
#include "cbor_bytes_and_nested/case.hh"
#include "cbor_int_keyed_mapping/case.hh"
#include "cbor_uint64_above_i64/case.hh"
#include "core_array_of_structs/case.hh"
#include "core_deep_nested_struct/case.hh"
#include "core_empty_containers/case.hh"
#include "core_field_aliases/case.hh"
#include "core_field_presence/case.hh"
#include "core_flat_primitives/case.hh"
#include "core_string_mapping/case.hh"
#include "flexbuffers_root_string/case.hh"
#include "flexbuffers_typed_vectors/case.hh"
#include "imp_bson_array_0/case.hh"
#include "imp_bson_binary_0/case.hh"
#include "imp_bson_binary_13/case.hh"
#include "imp_bson_boolean_0/case.hh"
#include "imp_bson_document_0/case.hh"
#include "imp_bson_document_1/case.hh"
#include "imp_bson_double_0/case.hh"
#include "imp_bson_int64_0/case.hh"
#include "imp_bson_null_0/case.hh"
#include "imp_bson_string_0/case.hh"
#include "imp_cbor_vec_53/case.hh"
#include "imp_cbor_vec_62/case.hh"
#include "imp_cbor_vec_64/case.hh"
#include "imp_cbor_vec_66/case.hh"
#include "imp_cbor_vec_67/case.hh"
#include "imp_cbor_vec_68/case.hh"
#include "imp_cbor_vec_69/case.hh"
#include "imp_cbor_vec_70/case.hh"
#include "imp_cbor_vec_81/case.hh"
#include "imp_flexbuffers_0533f10fe369/case.hh"
#include "imp_flexbuffers_1b8420c45c8b/case.hh"
#include "imp_flexbuffers_2adc830335e9/case.hh"
#include "imp_flexbuffers_2d0c2328a243/case.hh"
#include "imp_flexbuffers_2e4a3a75bc46/case.hh"
#include "imp_flexbuffers_3b09b814917d/case.hh"
#include "imp_flexbuffers_563b153ae658/case.hh"
#include "imp_flexbuffers_7cfbffceefe2/case.hh"
#include "imp_flexbuffers_8829b55aad01/case.hh"
#include "imp_flexbuffers_8ba1438724bc/case.hh"
#include "imp_flexbuffers_8d31c9901470/case.hh"
#include "imp_flexbuffers_96514bc1486a/case.hh"
#include "imp_flexbuffers_aa25a7f3f492/case.hh"
#include "imp_flexbuffers_b6bfbcd1821f/case.hh"
#include "imp_flexbuffers_c9476110e470/case.hh"
#include "imp_flexbuffers_ccbd2757808f/case.hh"
#include "imp_flexbuffers_ce37fa28289c/case.hh"
#include "imp_flexbuffers_cf7605ed1bc7/case.hh"
#include "imp_flexbuffers_d1675e3db997/case.hh"
#include "imp_flexbuffers_d619351b340d/case.hh"
#include "imp_flexbuffers_eb20bb4b2941/case.hh"
#include "imp_flexbuffers_f0a1060f8b34/case.hh"
#include "imp_flexbuffers_fa788167f8d1/case.hh"
#include "imp_flexbuffers_int_min_max_values/case.hh"
#include "imp_flexbuffers_uint_min_max_values/case.hh"
#include "imp_json_y_array_arrayswithspaces/case.hh"
#include "imp_json_y_array_empty/case.hh"
#include "imp_json_y_array_empty_string/case.hh"
#include "imp_json_y_array_false/case.hh"
#include "imp_json_y_array_heterogeneous/case.hh"
#include "imp_json_y_array_null/case.hh"
#include "imp_json_y_array_with_several_null/case.hh"
#include "imp_json_y_number/case.hh"
#include "imp_json_y_object/case.hh"
#include "imp_json_y_object_basic/case.hh"
#include "imp_json_y_object_empty/case.hh"
#include "imp_json_y_object_empty_key/case.hh"
#include "imp_json_y_object_extreme_numbers/case.hh"
#include "imp_json_y_object_long_strings/case.hh"
#include "imp_json_y_object_simple/case.hh"
#include "imp_json_y_string_space/case.hh"
#include "imp_json_y_structure_lonely_false/case.hh"
#include "imp_json_y_structure_lonely_int/case.hh"
#include "imp_json_y_structure_lonely_negative_real/case.hh"
#include "imp_json_y_structure_lonely_null/case.hh"
#include "imp_msgpack_12_binary_0/case.hh"
#include "imp_msgpack_40_array_0/case.hh"
#include "imp_msgpack_40_array_4/case.hh"
#include "imp_msgpack_41_map_0/case.hh"
#include "imp_msgpack_41_map_1/case.hh"
#include "imp_msgpack_41_map_2/case.hh"
#include "imp_msgpack_42_nested_0/case.hh"
#include "imp_msgpack_42_nested_1/case.hh"
#include "imp_msgpack_42_nested_2/case.hh"
#include "imp_msgpack_42_nested_3/case.hh"
#include "imp_toml_array_array_subtables/case.hh"
#include "imp_toml_array_bool/case.hh"
#include "imp_toml_array_empty/case.hh"
#include "imp_toml_array_hetergeneous/case.hh"
#include "imp_toml_array_mixed_int_array/case.hh"
#include "imp_toml_array_mixed_int_float/case.hh"
#include "imp_toml_array_mixed_int_string/case.hh"
#include "imp_toml_array_mixed_string_table/case.hh"
#include "imp_toml_array_nested/case.hh"
#include "imp_toml_array_nested_double/case.hh"
#include "imp_toml_array_nested_inline_table/case.hh"
#include "imp_toml_array_nospaces/case.hh"
#include "imp_toml_array_open_parent_table/case.hh"
#include "imp_toml_array_string_quote_comma_01/case.hh"
#include "imp_toml_array_table_array_string_backslash/case.hh"
#include "imp_toml_array_trailing_comma/case.hh"
#include "imp_toml_bool_bool/case.hh"
#include "imp_toml_comment_at_eof/case.hh"
#include "imp_toml_comment_noeol/case.hh"
#include "imp_toml_float_exponent_upper/case.hh"
#include "imp_toml_float_float/case.hh"
#include "imp_toml_float_long/case.hh"
#include "imp_toml_float_underscore/case.hh"
#include "imp_toml_float_zero/case.hh"
#include "imp_toml_inline_table_array_01/case.hh"
#include "imp_toml_inline_table_array_02/case.hh"
#include "imp_toml_inline_table_array_03/case.hh"
#include "imp_toml_inline_table_bool/case.hh"
#include "imp_toml_inline_table_empty/case.hh"
#include "imp_toml_inline_table_end_in_bool/case.hh"
#include "imp_toml_inline_table_inline_table/case.hh"
#include "imp_toml_inline_table_key_dotted_01/case.hh"
#include "imp_toml_inline_table_key_dotted_04/case.hh"
#include "imp_toml_inline_table_key_dotted_05/case.hh"
#include "imp_toml_inline_table_multiline/case.hh"
#include "imp_toml_inline_table_nest/case.hh"
#include "imp_toml_inline_table_spaces/case.hh"
#include "imp_toml_integer_float64_max/case.hh"
#include "imp_toml_integer_integer/case.hh"
#include "imp_toml_integer_literals/case.hh"
#include "imp_toml_integer_zero/case.hh"
#include "imp_toml_key_alphanum/case.hh"
#include "imp_toml_key_case_sensitive/case.hh"
#include "imp_toml_key_dotted_01/case.hh"
#include "imp_toml_key_dotted_02/case.hh"
#include "imp_toml_key_dotted_03/case.hh"
#include "imp_toml_key_dotted_04/case.hh"
#include "imp_toml_key_dotted_empty/case.hh"
#include "imp_toml_key_empty_03/case.hh"
#include "imp_toml_key_empty_04/case.hh"
#include "imp_toml_key_escapes/case.hh"
#include "imp_toml_key_like_date/case.hh"
#include "imp_toml_key_numeric_01/case.hh"
#include "imp_toml_key_numeric_02/case.hh"
#include "imp_toml_key_numeric_08/case.hh"
#include "imp_toml_key_quoted_dots/case.hh"
#include "imp_toml_key_space/case.hh"
#include "imp_toml_key_special_word/case.hh"
#include "imp_toml_key_start/case.hh"
#include "imp_toml_spec_1_0_0_array_0/case.hh"
#include "imp_toml_spec_1_0_0_array_1/case.hh"
#include "imp_toml_spec_1_0_0_array_of_tables_0/case.hh"
#include "imp_toml_spec_1_0_0_array_of_tables_1/case.hh"
#include "imp_toml_spec_1_0_0_array_of_tables_2/case.hh"
#include "imp_toml_spec_1_0_0_float_1/case.hh"
#include "imp_toml_spec_1_0_0_inline_table_0/case.hh"
#include "imp_toml_spec_1_0_0_inline_table_2/case.hh"
#include "imp_toml_spec_1_0_0_integer_2/case.hh"
#include "imp_toml_spec_1_0_0_keys_0/case.hh"
#include "imp_toml_spec_1_0_0_keys_1/case.hh"
#include "imp_toml_spec_1_0_0_keys_3/case.hh"
#include "imp_toml_spec_1_0_0_keys_4/case.hh"
#include "imp_toml_spec_1_0_0_keys_5/case.hh"
#include "imp_toml_spec_1_0_0_keys_7/case.hh"
#include "imp_toml_spec_1_0_0_string_3/case.hh"
#include "imp_toml_spec_1_0_0_table_0/case.hh"
#include "imp_toml_spec_1_0_0_table_1/case.hh"
#include "imp_toml_spec_1_0_0_table_2/case.hh"
#include "imp_toml_spec_1_0_0_table_3/case.hh"
#include "imp_toml_spec_1_0_0_table_4/case.hh"
#include "imp_toml_spec_1_0_0_table_5/case.hh"
#include "imp_toml_spec_1_0_0_table_8/case.hh"
#include "imp_toml_spec_1_0_0_table_9/case.hh"
#include "imp_toml_string_escape_tricky/case.hh"
#include "imp_toml_string_escapes/case.hh"
#include "imp_toml_string_multiline/case.hh"
#include "imp_toml_string_raw/case.hh"
#include "imp_toml_string_unicode_escape/case.hh"
#include "imp_toml_table_array_empty/case.hh"
#include "imp_toml_table_array_empty_name/case.hh"
#include "imp_toml_table_array_implicit/case.hh"
#include "imp_toml_table_array_implicit_and_explicit_after/case.hh"
#include "imp_toml_table_array_many/case.hh"
#include "imp_toml_table_array_nest/case.hh"
#include "imp_toml_table_array_table_array/case.hh"
#include "imp_toml_table_array_within_dotted/case.hh"
#include "imp_toml_table_empty_name/case.hh"
#include "imp_toml_table_keyword/case.hh"
#include "imp_toml_table_keyword_with_values/case.hh"
#include "imp_toml_table_names/case.hh"
#include "imp_toml_table_names_with_values/case.hh"
#include "imp_toml_table_no_eol_02/case.hh"
#include "imp_toml_table_sub/case.hh"
#include "imp_toml_table_sub_empty/case.hh"
#include "imp_toml_table_without_super_with_values/case.hh"
#include "imp_toml_valid_implicit_and_explicit_after/case.hh"
#include "imp_toml_valid_implicit_groups/case.hh"
#include "imp_toml_valid_multibyte/case.hh"
#include "imp_yaml_229q/case.hh"
#include "imp_yaml_26dv/case.hh"
#include "imp_yaml_2auy/case.hh"
#include "imp_yaml_2ebw/case.hh"
#include "imp_yaml_2sxe/case.hh"
#include "imp_yaml_2xxw/case.hh"
#include "imp_yaml_33x3/case.hh"
#include "imp_yaml_36f6/case.hh"
#include "imp_yaml_3alj/case.hh"
#include "imp_yaml_3gzx/case.hh"
#include "imp_yaml_3r3p/case.hh"
#include "imp_yaml_4wa9/case.hh"
#include "imp_yaml_4zym/case.hh"
#include "imp_yaml_57h4/case.hh"
#include "imp_yaml_5c5m/case.hh"
#include "imp_yaml_5kje/case.hh"
#include "imp_yaml_5t43/case.hh"
#include "imp_yaml_5we3/case.hh"
#include "imp_yaml_652z/case.hh"
#include "imp_yaml_6bct/case.hh"
#include "imp_yaml_6hb6/case.hh"
#include "imp_yaml_6jwb/case.hh"
#include "imp_yaml_6kgn/case.hh"
#include "imp_yaml_6sla/case.hh"
#include "imp_yaml_735y/case.hh"
#include "imp_yaml_74h7/case.hh"
#include "imp_yaml_7bmt/case.hh"
#include "imp_yaml_7bub/case.hh"
#include "imp_yaml_7zz5/case.hh"
#include "imp_yaml_87e4/case.hh"
#include "imp_yaml_8kb6/case.hh"
#include "imp_yaml_8qbe/case.hh"
#include "imp_yaml_8udb/case.hh"
#include "imp_yaml_93jh/case.hh"
#include "imp_yaml_9fmg/case.hh"
#include "imp_yaml_9j7a/case.hh"
#include "imp_yaml_9sa2/case.hh"
#include "imp_yaml_9u5k/case.hh"
#include "imp_yaml_a2m4/case.hh"
#include "imp_yaml_az63/case.hh"
#include "imp_yaml_c2dt/case.hh"
#include "imp_yaml_c4hz/case.hh"
#include "imp_yaml_cn3r/case.hh"
#include "imp_yaml_dbg4/case.hh"
#include "imp_yaml_dc7x/case.hh"
#include "imp_yaml_dhp8/case.hh"
#include "imp_yaml_dk95_03/case.hh"
#include "imp_yaml_f2c7/case.hh"
#include "imp_yaml_f3cp/case.hh"
#include "imp_yaml_fup4/case.hh"
#include "imp_yaml_g4rs/case.hh"
#include "imp_yaml_gh63/case.hh"
#include "imp_yaml_h2rw/case.hh"
#include "imp_yaml_j7pz/case.hh"
#include "imp_yaml_jr7v/case.hh"
#include "imp_yaml_jtv5/case.hh"
#include "imp_yaml_kmk3/case.hh"
#include "imp_yaml_lp6e/case.hh"
#include "imp_yaml_m6yh/case.hh"
#include "imp_yaml_nat4/case.hh"
#include "imp_yaml_q5mg/case.hh"
#include "imp_yaml_q88a/case.hh"
#include "imp_yaml_r52l/case.hh"
#include "imp_yaml_rlu9/case.hh"
#include "imp_yaml_rr7f/case.hh"
#include "imp_yaml_s4jq/case.hh"
#include "imp_yaml_s9e8/case.hh"
#include "imp_yaml_sm9w_00/case.hh"
#include "imp_yaml_syw4/case.hh"
#include "imp_yaml_ugm3/case.hh"
#include "imp_yaml_ukk6_01/case.hh"
#include "imp_yaml_w42u/case.hh"
#include "imp_yaml_yd5x/case.hh"
#include "imp_yaml_zf4x/case.hh"
#include "imp_yaml_zk9h/case.hh"
#include "imp_yaml_zwk4/case.hh"
#include "json_null_and_booleans/case.hh"
#include "json_root_array_of_objects/case.hh"
#include "json_unicode_and_escapes/case.hh"
#include "msgpack_int_boundaries/case.hh"
#include "schema_inv_duplicate_canonical_and_alias/case.hh"
#include "schema_inv_float_for_int/case.hh"
#include "schema_inv_int_for_bool/case.hh"
#include "schema_inv_missing_required/case.hh"
#include "schema_inv_negative_for_uint64/case.hh"
#include "schema_inv_string_for_int/case.hh"
#include "schema_inv_unknown_member/case.hh"
#include "toml_array_of_tables/case.hh"
#include "toml_special_keys_and_tables/case.hh"
#include "wire_bson_array_0/case.hh"
#include "wire_bson_array_1/case.hh"
#include "wire_bson_array_2/case.hh"
#include "wire_bson_boolean_0/case.hh"
#include "wire_bson_document_0/case.hh"
#include "wire_bson_document_1/case.hh"
#include "wire_bson_document_2/case.hh"
#include "wire_bson_document_3/case.hh"
#include "wire_cbor_trailing_byte/case.hh"
#include "wire_cbor_truncated_array/case.hh"
#include "wire_cbor_truncated_string/case.hh"
#include "wire_flexbuffers_empty/case.hh"
#include "wire_flexbuffers_invalid_root_offset/case.hh"
#include "wire_flexbuffers_truncated/case.hh"
#include "wire_json_n_array_1_true_without_comma/case.hh"
#include "wire_json_n_array_unclosed/case.hh"
#include "wire_json_n_number_0_1_2/case.hh"
#include "wire_json_n_object_trailing_comma/case.hh"
#include "wire_json_n_object_unquoted_key/case.hh"
#include "wire_json_n_string_1_surrogate_then_escape/case.hh"
#include "wire_json_n_string_unescaped_newline/case.hh"
#include "wire_json_n_structure_trailing/case.hh"
#include "wire_msgpack_never_used_c1/case.hh"
#include "wire_msgpack_trailing_byte/case.hh"
#include "wire_msgpack_truncated_map/case.hh"
#include "wire_toml_array_double_comma_01/case.hh"
#include "wire_toml_array_double_comma_02/case.hh"
#include "wire_toml_array_extend_defined_aot/case.hh"
#include "wire_toml_array_extending_table/case.hh"
#include "wire_toml_array_missing_separator_01/case.hh"
#include "wire_toml_array_missing_separator_02/case.hh"
#include "wire_toml_array_no_close_01/case.hh"
#include "wire_toml_array_no_close_02/case.hh"
#include "wire_yaml_unterminated_flow/case.hh"
#include "wire_yaml_unterminated_quote/case.hh"
#include "yaml_non_finite_floats/case.hh"

namespace matrix_cases {

template <class Typed, class Wire>
auto visit(std::string_view id, Typed typed, Wire wire) -> int {
  if (id == "bson_document_with_binary_and_null")
    return typed
        .template operator()<bson_document_with_binary_and_null::Schema>();
  if (id == "cbor_bytes_and_nested")
    return typed.template operator()<cbor_bytes_and_nested::Schema>();
  if (id == "cbor_int_keyed_mapping")
    return typed.template operator()<cbor_int_keyed_mapping::Schema>();
  if (id == "cbor_uint64_above_i64")
    return typed.template operator()<cbor_uint64_above_i64::Schema>();
  if (id == "core_array_of_structs")
    return typed.template operator()<core_array_of_structs::Schema>();
  if (id == "core_deep_nested_struct")
    return typed.template operator()<core_deep_nested_struct::Schema>();
  if (id == "core_empty_containers")
    return typed.template operator()<core_empty_containers::Schema>();
  if (id == "core_field_aliases")
    return typed.template operator()<core_field_aliases::Schema>();
  if (id == "core_field_presence")
    return typed.template operator()<core_field_presence::Schema>();
  if (id == "core_flat_primitives")
    return typed.template operator()<core_flat_primitives::Schema>();
  if (id == "core_string_mapping")
    return typed.template operator()<core_string_mapping::Schema>();
  if (id == "flexbuffers_root_string")
    return typed.template operator()<flexbuffers_root_string::Schema>();
  if (id == "flexbuffers_typed_vectors")
    return typed.template operator()<flexbuffers_typed_vectors::Schema>();
  if (id == "imp_bson_array_0")
    return typed.template operator()<imp_bson_array_0::Schema>();
  if (id == "imp_bson_binary_0")
    return typed.template operator()<imp_bson_binary_0::Schema>();
  if (id == "imp_bson_binary_13")
    return typed.template operator()<imp_bson_binary_13::Schema>();
  if (id == "imp_bson_boolean_0")
    return typed.template operator()<imp_bson_boolean_0::Schema>();
  if (id == "imp_bson_document_0")
    return typed.template operator()<imp_bson_document_0::Schema>();
  if (id == "imp_bson_document_1")
    return typed.template operator()<imp_bson_document_1::Schema>();
  if (id == "imp_bson_double_0")
    return typed.template operator()<imp_bson_double_0::Schema>();
  if (id == "imp_bson_int64_0")
    return typed.template operator()<imp_bson_int64_0::Schema>();
  if (id == "imp_bson_null_0")
    return typed.template operator()<imp_bson_null_0::Schema>();
  if (id == "imp_bson_string_0")
    return typed.template operator()<imp_bson_string_0::Schema>();
  if (id == "imp_cbor_vec_53")
    return typed.template operator()<imp_cbor_vec_53::Schema>();
  if (id == "imp_cbor_vec_62")
    return typed.template operator()<imp_cbor_vec_62::Schema>();
  if (id == "imp_cbor_vec_64")
    return typed.template operator()<imp_cbor_vec_64::Schema>();
  if (id == "imp_cbor_vec_66")
    return typed.template operator()<imp_cbor_vec_66::Schema>();
  if (id == "imp_cbor_vec_67")
    return typed.template operator()<imp_cbor_vec_67::Schema>();
  if (id == "imp_cbor_vec_68")
    return typed.template operator()<imp_cbor_vec_68::Schema>();
  if (id == "imp_cbor_vec_69")
    return typed.template operator()<imp_cbor_vec_69::Schema>();
  if (id == "imp_cbor_vec_70")
    return typed.template operator()<imp_cbor_vec_70::Schema>();
  if (id == "imp_cbor_vec_81")
    return typed.template operator()<imp_cbor_vec_81::Schema>();
  if (id == "imp_flexbuffers_0533f10fe369")
    return typed.template operator()<imp_flexbuffers_0533f10fe369::Schema>();
  if (id == "imp_flexbuffers_1b8420c45c8b")
    return typed.template operator()<imp_flexbuffers_1b8420c45c8b::Schema>();
  if (id == "imp_flexbuffers_2adc830335e9")
    return typed.template operator()<imp_flexbuffers_2adc830335e9::Schema>();
  if (id == "imp_flexbuffers_2d0c2328a243")
    return typed.template operator()<imp_flexbuffers_2d0c2328a243::Schema>();
  if (id == "imp_flexbuffers_2e4a3a75bc46")
    return typed.template operator()<imp_flexbuffers_2e4a3a75bc46::Schema>();
  if (id == "imp_flexbuffers_3b09b814917d")
    return typed.template operator()<imp_flexbuffers_3b09b814917d::Schema>();
  if (id == "imp_flexbuffers_563b153ae658")
    return typed.template operator()<imp_flexbuffers_563b153ae658::Schema>();
  if (id == "imp_flexbuffers_7cfbffceefe2")
    return typed.template operator()<imp_flexbuffers_7cfbffceefe2::Schema>();
  if (id == "imp_flexbuffers_8829b55aad01")
    return typed.template operator()<imp_flexbuffers_8829b55aad01::Schema>();
  if (id == "imp_flexbuffers_8ba1438724bc")
    return typed.template operator()<imp_flexbuffers_8ba1438724bc::Schema>();
  if (id == "imp_flexbuffers_8d31c9901470")
    return typed.template operator()<imp_flexbuffers_8d31c9901470::Schema>();
  if (id == "imp_flexbuffers_96514bc1486a")
    return typed.template operator()<imp_flexbuffers_96514bc1486a::Schema>();
  if (id == "imp_flexbuffers_aa25a7f3f492")
    return typed.template operator()<imp_flexbuffers_aa25a7f3f492::Schema>();
  if (id == "imp_flexbuffers_b6bfbcd1821f")
    return typed.template operator()<imp_flexbuffers_b6bfbcd1821f::Schema>();
  if (id == "imp_flexbuffers_c9476110e470")
    return typed.template operator()<imp_flexbuffers_c9476110e470::Schema>();
  if (id == "imp_flexbuffers_ccbd2757808f")
    return typed.template operator()<imp_flexbuffers_ccbd2757808f::Schema>();
  if (id == "imp_flexbuffers_ce37fa28289c")
    return typed.template operator()<imp_flexbuffers_ce37fa28289c::Schema>();
  if (id == "imp_flexbuffers_cf7605ed1bc7")
    return typed.template operator()<imp_flexbuffers_cf7605ed1bc7::Schema>();
  if (id == "imp_flexbuffers_d1675e3db997")
    return typed.template operator()<imp_flexbuffers_d1675e3db997::Schema>();
  if (id == "imp_flexbuffers_d619351b340d")
    return typed.template operator()<imp_flexbuffers_d619351b340d::Schema>();
  if (id == "imp_flexbuffers_eb20bb4b2941")
    return typed.template operator()<imp_flexbuffers_eb20bb4b2941::Schema>();
  if (id == "imp_flexbuffers_f0a1060f8b34")
    return typed.template operator()<imp_flexbuffers_f0a1060f8b34::Schema>();
  if (id == "imp_flexbuffers_fa788167f8d1")
    return typed.template operator()<imp_flexbuffers_fa788167f8d1::Schema>();
  if (id == "imp_flexbuffers_int_min_max_values")
    return typed
        .template operator()<imp_flexbuffers_int_min_max_values::Schema>();
  if (id == "imp_flexbuffers_uint_min_max_values")
    return typed
        .template operator()<imp_flexbuffers_uint_min_max_values::Schema>();
  if (id == "imp_json_y_array_arrayswithspaces")
    return typed
        .template operator()<imp_json_y_array_arrayswithspaces::Schema>();
  if (id == "imp_json_y_array_empty")
    return typed.template operator()<imp_json_y_array_empty::Schema>();
  if (id == "imp_json_y_array_empty_string")
    return typed.template operator()<imp_json_y_array_empty_string::Schema>();
  if (id == "imp_json_y_array_false")
    return typed.template operator()<imp_json_y_array_false::Schema>();
  if (id == "imp_json_y_array_heterogeneous")
    return typed.template operator()<imp_json_y_array_heterogeneous::Schema>();
  if (id == "imp_json_y_array_null")
    return typed.template operator()<imp_json_y_array_null::Schema>();
  if (id == "imp_json_y_array_with_several_null")
    return typed
        .template operator()<imp_json_y_array_with_several_null::Schema>();
  if (id == "imp_json_y_number")
    return typed.template operator()<imp_json_y_number::Schema>();
  if (id == "imp_json_y_object")
    return typed.template operator()<imp_json_y_object::Schema>();
  if (id == "imp_json_y_object_basic")
    return typed.template operator()<imp_json_y_object_basic::Schema>();
  if (id == "imp_json_y_object_empty")
    return typed.template operator()<imp_json_y_object_empty::Schema>();
  if (id == "imp_json_y_object_empty_key")
    return typed.template operator()<imp_json_y_object_empty_key::Schema>();
  if (id == "imp_json_y_object_extreme_numbers")
    return typed
        .template operator()<imp_json_y_object_extreme_numbers::Schema>();
  if (id == "imp_json_y_object_long_strings")
    return typed.template operator()<imp_json_y_object_long_strings::Schema>();
  if (id == "imp_json_y_object_simple")
    return typed.template operator()<imp_json_y_object_simple::Schema>();
  if (id == "imp_json_y_string_space")
    return typed.template operator()<imp_json_y_string_space::Schema>();
  if (id == "imp_json_y_structure_lonely_false")
    return typed
        .template operator()<imp_json_y_structure_lonely_false::Schema>();
  if (id == "imp_json_y_structure_lonely_int")
    return typed.template operator()<imp_json_y_structure_lonely_int::Schema>();
  if (id == "imp_json_y_structure_lonely_negative_real")
    return typed.template
    operator()<imp_json_y_structure_lonely_negative_real::Schema>();
  if (id == "imp_json_y_structure_lonely_null")
    return typed.template operator()<imp_json_y_structure_lonely_null::Schema>();
  if (id == "imp_msgpack_12_binary_0")
    return typed.template operator()<imp_msgpack_12_binary_0::Schema>();
  if (id == "imp_msgpack_40_array_0")
    return typed.template operator()<imp_msgpack_40_array_0::Schema>();
  if (id == "imp_msgpack_40_array_4")
    return typed.template operator()<imp_msgpack_40_array_4::Schema>();
  if (id == "imp_msgpack_41_map_0")
    return typed.template operator()<imp_msgpack_41_map_0::Schema>();
  if (id == "imp_msgpack_41_map_1")
    return typed.template operator()<imp_msgpack_41_map_1::Schema>();
  if (id == "imp_msgpack_41_map_2")
    return typed.template operator()<imp_msgpack_41_map_2::Schema>();
  if (id == "imp_msgpack_42_nested_0")
    return typed.template operator()<imp_msgpack_42_nested_0::Schema>();
  if (id == "imp_msgpack_42_nested_1")
    return typed.template operator()<imp_msgpack_42_nested_1::Schema>();
  if (id == "imp_msgpack_42_nested_2")
    return typed.template operator()<imp_msgpack_42_nested_2::Schema>();
  if (id == "imp_msgpack_42_nested_3")
    return typed.template operator()<imp_msgpack_42_nested_3::Schema>();
  if (id == "imp_toml_array_array_subtables")
    return typed.template operator()<imp_toml_array_array_subtables::Schema>();
  if (id == "imp_toml_array_bool")
    return typed.template operator()<imp_toml_array_bool::Schema>();
  if (id == "imp_toml_array_empty")
    return typed.template operator()<imp_toml_array_empty::Schema>();
  if (id == "imp_toml_array_hetergeneous")
    return typed.template operator()<imp_toml_array_hetergeneous::Schema>();
  if (id == "imp_toml_array_mixed_int_array")
    return typed.template operator()<imp_toml_array_mixed_int_array::Schema>();
  if (id == "imp_toml_array_mixed_int_float")
    return typed.template operator()<imp_toml_array_mixed_int_float::Schema>();
  if (id == "imp_toml_array_mixed_int_string")
    return typed.template operator()<imp_toml_array_mixed_int_string::Schema>();
  if (id == "imp_toml_array_mixed_string_table")
    return typed
        .template operator()<imp_toml_array_mixed_string_table::Schema>();
  if (id == "imp_toml_array_nested")
    return typed.template operator()<imp_toml_array_nested::Schema>();
  if (id == "imp_toml_array_nested_double")
    return typed.template operator()<imp_toml_array_nested_double::Schema>();
  if (id == "imp_toml_array_nested_inline_table")
    return typed
        .template operator()<imp_toml_array_nested_inline_table::Schema>();
  if (id == "imp_toml_array_nospaces")
    return typed.template operator()<imp_toml_array_nospaces::Schema>();
  if (id == "imp_toml_array_open_parent_table")
    return typed.template operator()<imp_toml_array_open_parent_table::Schema>();
  if (id == "imp_toml_array_string_quote_comma_01")
    return typed
        .template operator()<imp_toml_array_string_quote_comma_01::Schema>();
  if (id == "imp_toml_array_table_array_string_backslash")
    return typed.template
    operator()<imp_toml_array_table_array_string_backslash::Schema>();
  if (id == "imp_toml_array_trailing_comma")
    return typed.template operator()<imp_toml_array_trailing_comma::Schema>();
  if (id == "imp_toml_bool_bool")
    return typed.template operator()<imp_toml_bool_bool::Schema>();
  if (id == "imp_toml_comment_at_eof")
    return typed.template operator()<imp_toml_comment_at_eof::Schema>();
  if (id == "imp_toml_comment_noeol")
    return typed.template operator()<imp_toml_comment_noeol::Schema>();
  if (id == "imp_toml_float_exponent_upper")
    return typed.template operator()<imp_toml_float_exponent_upper::Schema>();
  if (id == "imp_toml_float_float")
    return typed.template operator()<imp_toml_float_float::Schema>();
  if (id == "imp_toml_float_long")
    return typed.template operator()<imp_toml_float_long::Schema>();
  if (id == "imp_toml_float_underscore")
    return typed.template operator()<imp_toml_float_underscore::Schema>();
  if (id == "imp_toml_float_zero")
    return typed.template operator()<imp_toml_float_zero::Schema>();
  if (id == "imp_toml_inline_table_array_01")
    return typed.template operator()<imp_toml_inline_table_array_01::Schema>();
  if (id == "imp_toml_inline_table_array_02")
    return typed.template operator()<imp_toml_inline_table_array_02::Schema>();
  if (id == "imp_toml_inline_table_array_03")
    return typed.template operator()<imp_toml_inline_table_array_03::Schema>();
  if (id == "imp_toml_inline_table_bool")
    return typed.template operator()<imp_toml_inline_table_bool::Schema>();
  if (id == "imp_toml_inline_table_empty")
    return typed.template operator()<imp_toml_inline_table_empty::Schema>();
  if (id == "imp_toml_inline_table_end_in_bool")
    return typed
        .template operator()<imp_toml_inline_table_end_in_bool::Schema>();
  if (id == "imp_toml_inline_table_inline_table")
    return typed
        .template operator()<imp_toml_inline_table_inline_table::Schema>();
  if (id == "imp_toml_inline_table_key_dotted_01")
    return typed
        .template operator()<imp_toml_inline_table_key_dotted_01::Schema>();
  if (id == "imp_toml_inline_table_key_dotted_04")
    return typed
        .template operator()<imp_toml_inline_table_key_dotted_04::Schema>();
  if (id == "imp_toml_inline_table_key_dotted_05")
    return typed
        .template operator()<imp_toml_inline_table_key_dotted_05::Schema>();
  if (id == "imp_toml_inline_table_multiline")
    return typed.template operator()<imp_toml_inline_table_multiline::Schema>();
  if (id == "imp_toml_inline_table_nest")
    return typed.template operator()<imp_toml_inline_table_nest::Schema>();
  if (id == "imp_toml_inline_table_spaces")
    return typed.template operator()<imp_toml_inline_table_spaces::Schema>();
  if (id == "imp_toml_integer_float64_max")
    return typed.template operator()<imp_toml_integer_float64_max::Schema>();
  if (id == "imp_toml_integer_integer")
    return typed.template operator()<imp_toml_integer_integer::Schema>();
  if (id == "imp_toml_integer_literals")
    return typed.template operator()<imp_toml_integer_literals::Schema>();
  if (id == "imp_toml_integer_zero")
    return typed.template operator()<imp_toml_integer_zero::Schema>();
  if (id == "imp_toml_key_alphanum")
    return typed.template operator()<imp_toml_key_alphanum::Schema>();
  if (id == "imp_toml_key_case_sensitive")
    return typed.template operator()<imp_toml_key_case_sensitive::Schema>();
  if (id == "imp_toml_key_dotted_01")
    return typed.template operator()<imp_toml_key_dotted_01::Schema>();
  if (id == "imp_toml_key_dotted_02")
    return typed.template operator()<imp_toml_key_dotted_02::Schema>();
  if (id == "imp_toml_key_dotted_03")
    return typed.template operator()<imp_toml_key_dotted_03::Schema>();
  if (id == "imp_toml_key_dotted_04")
    return typed.template operator()<imp_toml_key_dotted_04::Schema>();
  if (id == "imp_toml_key_dotted_empty")
    return typed.template operator()<imp_toml_key_dotted_empty::Schema>();
  if (id == "imp_toml_key_empty_03")
    return typed.template operator()<imp_toml_key_empty_03::Schema>();
  if (id == "imp_toml_key_empty_04")
    return typed.template operator()<imp_toml_key_empty_04::Schema>();
  if (id == "imp_toml_key_escapes")
    return typed.template operator()<imp_toml_key_escapes::Schema>();
  if (id == "imp_toml_key_like_date")
    return typed.template operator()<imp_toml_key_like_date::Schema>();
  if (id == "imp_toml_key_numeric_01")
    return typed.template operator()<imp_toml_key_numeric_01::Schema>();
  if (id == "imp_toml_key_numeric_02")
    return typed.template operator()<imp_toml_key_numeric_02::Schema>();
  if (id == "imp_toml_key_numeric_08")
    return typed.template operator()<imp_toml_key_numeric_08::Schema>();
  if (id == "imp_toml_key_quoted_dots")
    return typed.template operator()<imp_toml_key_quoted_dots::Schema>();
  if (id == "imp_toml_key_space")
    return typed.template operator()<imp_toml_key_space::Schema>();
  if (id == "imp_toml_key_special_word")
    return typed.template operator()<imp_toml_key_special_word::Schema>();
  if (id == "imp_toml_key_start")
    return typed.template operator()<imp_toml_key_start::Schema>();
  if (id == "imp_toml_spec_1_0_0_array_0")
    return typed.template operator()<imp_toml_spec_1_0_0_array_0::Schema>();
  if (id == "imp_toml_spec_1_0_0_array_1")
    return typed.template operator()<imp_toml_spec_1_0_0_array_1::Schema>();
  if (id == "imp_toml_spec_1_0_0_array_of_tables_0")
    return typed
        .template operator()<imp_toml_spec_1_0_0_array_of_tables_0::Schema>();
  if (id == "imp_toml_spec_1_0_0_array_of_tables_1")
    return typed
        .template operator()<imp_toml_spec_1_0_0_array_of_tables_1::Schema>();
  if (id == "imp_toml_spec_1_0_0_array_of_tables_2")
    return typed
        .template operator()<imp_toml_spec_1_0_0_array_of_tables_2::Schema>();
  if (id == "imp_toml_spec_1_0_0_float_1")
    return typed.template operator()<imp_toml_spec_1_0_0_float_1::Schema>();
  if (id == "imp_toml_spec_1_0_0_inline_table_0")
    return typed
        .template operator()<imp_toml_spec_1_0_0_inline_table_0::Schema>();
  if (id == "imp_toml_spec_1_0_0_inline_table_2")
    return typed
        .template operator()<imp_toml_spec_1_0_0_inline_table_2::Schema>();
  if (id == "imp_toml_spec_1_0_0_integer_2")
    return typed.template operator()<imp_toml_spec_1_0_0_integer_2::Schema>();
  if (id == "imp_toml_spec_1_0_0_keys_0")
    return typed.template operator()<imp_toml_spec_1_0_0_keys_0::Schema>();
  if (id == "imp_toml_spec_1_0_0_keys_1")
    return typed.template operator()<imp_toml_spec_1_0_0_keys_1::Schema>();
  if (id == "imp_toml_spec_1_0_0_keys_3")
    return typed.template operator()<imp_toml_spec_1_0_0_keys_3::Schema>();
  if (id == "imp_toml_spec_1_0_0_keys_4")
    return typed.template operator()<imp_toml_spec_1_0_0_keys_4::Schema>();
  if (id == "imp_toml_spec_1_0_0_keys_5")
    return typed.template operator()<imp_toml_spec_1_0_0_keys_5::Schema>();
  if (id == "imp_toml_spec_1_0_0_keys_7")
    return typed.template operator()<imp_toml_spec_1_0_0_keys_7::Schema>();
  if (id == "imp_toml_spec_1_0_0_string_3")
    return typed.template operator()<imp_toml_spec_1_0_0_string_3::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_0")
    return typed.template operator()<imp_toml_spec_1_0_0_table_0::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_1")
    return typed.template operator()<imp_toml_spec_1_0_0_table_1::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_2")
    return typed.template operator()<imp_toml_spec_1_0_0_table_2::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_3")
    return typed.template operator()<imp_toml_spec_1_0_0_table_3::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_4")
    return typed.template operator()<imp_toml_spec_1_0_0_table_4::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_5")
    return typed.template operator()<imp_toml_spec_1_0_0_table_5::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_8")
    return typed.template operator()<imp_toml_spec_1_0_0_table_8::Schema>();
  if (id == "imp_toml_spec_1_0_0_table_9")
    return typed.template operator()<imp_toml_spec_1_0_0_table_9::Schema>();
  if (id == "imp_toml_string_escape_tricky")
    return typed.template operator()<imp_toml_string_escape_tricky::Schema>();
  if (id == "imp_toml_string_escapes")
    return typed.template operator()<imp_toml_string_escapes::Schema>();
  if (id == "imp_toml_string_multiline")
    return typed.template operator()<imp_toml_string_multiline::Schema>();
  if (id == "imp_toml_string_raw")
    return typed.template operator()<imp_toml_string_raw::Schema>();
  if (id == "imp_toml_string_unicode_escape")
    return typed.template operator()<imp_toml_string_unicode_escape::Schema>();
  if (id == "imp_toml_table_array_empty")
    return typed.template operator()<imp_toml_table_array_empty::Schema>();
  if (id == "imp_toml_table_array_empty_name")
    return typed.template operator()<imp_toml_table_array_empty_name::Schema>();
  if (id == "imp_toml_table_array_implicit")
    return typed.template operator()<imp_toml_table_array_implicit::Schema>();
  if (id == "imp_toml_table_array_implicit_and_explicit_after")
    return typed.template
    operator()<imp_toml_table_array_implicit_and_explicit_after::Schema>();
  if (id == "imp_toml_table_array_many")
    return typed.template operator()<imp_toml_table_array_many::Schema>();
  if (id == "imp_toml_table_array_nest")
    return typed.template operator()<imp_toml_table_array_nest::Schema>();
  if (id == "imp_toml_table_array_table_array")
    return typed.template operator()<imp_toml_table_array_table_array::Schema>();
  if (id == "imp_toml_table_array_within_dotted")
    return typed
        .template operator()<imp_toml_table_array_within_dotted::Schema>();
  if (id == "imp_toml_table_empty_name")
    return typed.template operator()<imp_toml_table_empty_name::Schema>();
  if (id == "imp_toml_table_keyword")
    return typed.template operator()<imp_toml_table_keyword::Schema>();
  if (id == "imp_toml_table_keyword_with_values")
    return typed
        .template operator()<imp_toml_table_keyword_with_values::Schema>();
  if (id == "imp_toml_table_names")
    return typed.template operator()<imp_toml_table_names::Schema>();
  if (id == "imp_toml_table_names_with_values")
    return typed.template operator()<imp_toml_table_names_with_values::Schema>();
  if (id == "imp_toml_table_no_eol_02")
    return typed.template operator()<imp_toml_table_no_eol_02::Schema>();
  if (id == "imp_toml_table_sub")
    return typed.template operator()<imp_toml_table_sub::Schema>();
  if (id == "imp_toml_table_sub_empty")
    return typed.template operator()<imp_toml_table_sub_empty::Schema>();
  if (id == "imp_toml_table_without_super_with_values")
    return typed
        .template operator()<imp_toml_table_without_super_with_values::Schema>();
  if (id == "imp_toml_valid_implicit_and_explicit_after")
    return typed.template
    operator()<imp_toml_valid_implicit_and_explicit_after::Schema>();
  if (id == "imp_toml_valid_implicit_groups")
    return typed.template operator()<imp_toml_valid_implicit_groups::Schema>();
  if (id == "imp_toml_valid_multibyte")
    return typed.template operator()<imp_toml_valid_multibyte::Schema>();
  if (id == "imp_yaml_229q")
    return typed.template operator()<imp_yaml_229q::Schema>();
  if (id == "imp_yaml_26dv")
    return typed.template operator()<imp_yaml_26dv::Schema>();
  if (id == "imp_yaml_2auy")
    return typed.template operator()<imp_yaml_2auy::Schema>();
  if (id == "imp_yaml_2ebw")
    return typed.template operator()<imp_yaml_2ebw::Schema>();
  if (id == "imp_yaml_2sxe")
    return typed.template operator()<imp_yaml_2sxe::Schema>();
  if (id == "imp_yaml_2xxw")
    return typed.template operator()<imp_yaml_2xxw::Schema>();
  if (id == "imp_yaml_33x3")
    return typed.template operator()<imp_yaml_33x3::Schema>();
  if (id == "imp_yaml_36f6")
    return typed.template operator()<imp_yaml_36f6::Schema>();
  if (id == "imp_yaml_3alj")
    return typed.template operator()<imp_yaml_3alj::Schema>();
  if (id == "imp_yaml_3gzx")
    return typed.template operator()<imp_yaml_3gzx::Schema>();
  if (id == "imp_yaml_3r3p")
    return typed.template operator()<imp_yaml_3r3p::Schema>();
  if (id == "imp_yaml_4wa9")
    return typed.template operator()<imp_yaml_4wa9::Schema>();
  if (id == "imp_yaml_4zym")
    return typed.template operator()<imp_yaml_4zym::Schema>();
  if (id == "imp_yaml_57h4")
    return typed.template operator()<imp_yaml_57h4::Schema>();
  if (id == "imp_yaml_5c5m")
    return typed.template operator()<imp_yaml_5c5m::Schema>();
  if (id == "imp_yaml_5kje")
    return typed.template operator()<imp_yaml_5kje::Schema>();
  if (id == "imp_yaml_5t43")
    return typed.template operator()<imp_yaml_5t43::Schema>();
  if (id == "imp_yaml_5we3")
    return typed.template operator()<imp_yaml_5we3::Schema>();
  if (id == "imp_yaml_652z")
    return typed.template operator()<imp_yaml_652z::Schema>();
  if (id == "imp_yaml_6bct")
    return typed.template operator()<imp_yaml_6bct::Schema>();
  if (id == "imp_yaml_6hb6")
    return typed.template operator()<imp_yaml_6hb6::Schema>();
  if (id == "imp_yaml_6jwb")
    return typed.template operator()<imp_yaml_6jwb::Schema>();
  if (id == "imp_yaml_6kgn")
    return typed.template operator()<imp_yaml_6kgn::Schema>();
  if (id == "imp_yaml_6sla")
    return typed.template operator()<imp_yaml_6sla::Schema>();
  if (id == "imp_yaml_735y")
    return typed.template operator()<imp_yaml_735y::Schema>();
  if (id == "imp_yaml_74h7")
    return typed.template operator()<imp_yaml_74h7::Schema>();
  if (id == "imp_yaml_7bmt")
    return typed.template operator()<imp_yaml_7bmt::Schema>();
  if (id == "imp_yaml_7bub")
    return typed.template operator()<imp_yaml_7bub::Schema>();
  if (id == "imp_yaml_7zz5")
    return typed.template operator()<imp_yaml_7zz5::Schema>();
  if (id == "imp_yaml_87e4")
    return typed.template operator()<imp_yaml_87e4::Schema>();
  if (id == "imp_yaml_8kb6")
    return typed.template operator()<imp_yaml_8kb6::Schema>();
  if (id == "imp_yaml_8qbe")
    return typed.template operator()<imp_yaml_8qbe::Schema>();
  if (id == "imp_yaml_8udb")
    return typed.template operator()<imp_yaml_8udb::Schema>();
  if (id == "imp_yaml_93jh")
    return typed.template operator()<imp_yaml_93jh::Schema>();
  if (id == "imp_yaml_9fmg")
    return typed.template operator()<imp_yaml_9fmg::Schema>();
  if (id == "imp_yaml_9j7a")
    return typed.template operator()<imp_yaml_9j7a::Schema>();
  if (id == "imp_yaml_9sa2")
    return typed.template operator()<imp_yaml_9sa2::Schema>();
  if (id == "imp_yaml_9u5k")
    return typed.template operator()<imp_yaml_9u5k::Schema>();
  if (id == "imp_yaml_a2m4")
    return typed.template operator()<imp_yaml_a2m4::Schema>();
  if (id == "imp_yaml_az63")
    return typed.template operator()<imp_yaml_az63::Schema>();
  if (id == "imp_yaml_c2dt")
    return typed.template operator()<imp_yaml_c2dt::Schema>();
  if (id == "imp_yaml_c4hz")
    return typed.template operator()<imp_yaml_c4hz::Schema>();
  if (id == "imp_yaml_cn3r")
    return typed.template operator()<imp_yaml_cn3r::Schema>();
  if (id == "imp_yaml_dbg4")
    return typed.template operator()<imp_yaml_dbg4::Schema>();
  if (id == "imp_yaml_dc7x")
    return typed.template operator()<imp_yaml_dc7x::Schema>();
  if (id == "imp_yaml_dhp8")
    return typed.template operator()<imp_yaml_dhp8::Schema>();
  if (id == "imp_yaml_dk95_03")
    return typed.template operator()<imp_yaml_dk95_03::Schema>();
  if (id == "imp_yaml_f2c7")
    return typed.template operator()<imp_yaml_f2c7::Schema>();
  if (id == "imp_yaml_f3cp")
    return typed.template operator()<imp_yaml_f3cp::Schema>();
  if (id == "imp_yaml_fup4")
    return typed.template operator()<imp_yaml_fup4::Schema>();
  if (id == "imp_yaml_g4rs")
    return typed.template operator()<imp_yaml_g4rs::Schema>();
  if (id == "imp_yaml_gh63")
    return typed.template operator()<imp_yaml_gh63::Schema>();
  if (id == "imp_yaml_h2rw")
    return typed.template operator()<imp_yaml_h2rw::Schema>();
  if (id == "imp_yaml_j7pz")
    return typed.template operator()<imp_yaml_j7pz::Schema>();
  if (id == "imp_yaml_jr7v")
    return typed.template operator()<imp_yaml_jr7v::Schema>();
  if (id == "imp_yaml_jtv5")
    return typed.template operator()<imp_yaml_jtv5::Schema>();
  if (id == "imp_yaml_kmk3")
    return typed.template operator()<imp_yaml_kmk3::Schema>();
  if (id == "imp_yaml_lp6e")
    return typed.template operator()<imp_yaml_lp6e::Schema>();
  if (id == "imp_yaml_m6yh")
    return typed.template operator()<imp_yaml_m6yh::Schema>();
  if (id == "imp_yaml_nat4")
    return typed.template operator()<imp_yaml_nat4::Schema>();
  if (id == "imp_yaml_q5mg")
    return typed.template operator()<imp_yaml_q5mg::Schema>();
  if (id == "imp_yaml_q88a")
    return typed.template operator()<imp_yaml_q88a::Schema>();
  if (id == "imp_yaml_r52l")
    return typed.template operator()<imp_yaml_r52l::Schema>();
  if (id == "imp_yaml_rlu9")
    return typed.template operator()<imp_yaml_rlu9::Schema>();
  if (id == "imp_yaml_rr7f")
    return typed.template operator()<imp_yaml_rr7f::Schema>();
  if (id == "imp_yaml_s4jq")
    return typed.template operator()<imp_yaml_s4jq::Schema>();
  if (id == "imp_yaml_s9e8")
    return typed.template operator()<imp_yaml_s9e8::Schema>();
  if (id == "imp_yaml_sm9w_00")
    return typed.template operator()<imp_yaml_sm9w_00::Schema>();
  if (id == "imp_yaml_syw4")
    return typed.template operator()<imp_yaml_syw4::Schema>();
  if (id == "imp_yaml_ugm3")
    return typed.template operator()<imp_yaml_ugm3::Schema>();
  if (id == "imp_yaml_ukk6_01")
    return typed.template operator()<imp_yaml_ukk6_01::Schema>();
  if (id == "imp_yaml_w42u")
    return typed.template operator()<imp_yaml_w42u::Schema>();
  if (id == "imp_yaml_yd5x")
    return typed.template operator()<imp_yaml_yd5x::Schema>();
  if (id == "imp_yaml_zf4x")
    return typed.template operator()<imp_yaml_zf4x::Schema>();
  if (id == "imp_yaml_zk9h")
    return typed.template operator()<imp_yaml_zk9h::Schema>();
  if (id == "imp_yaml_zwk4")
    return typed.template operator()<imp_yaml_zwk4::Schema>();
  if (id == "json_null_and_booleans")
    return typed.template operator()<json_null_and_booleans::Schema>();
  if (id == "json_root_array_of_objects")
    return typed.template operator()<json_root_array_of_objects::Schema>();
  if (id == "json_unicode_and_escapes")
    return typed.template operator()<json_unicode_and_escapes::Schema>();
  if (id == "msgpack_int_boundaries")
    return typed.template operator()<msgpack_int_boundaries::Schema>();
  if (id == "schema_inv_duplicate_canonical_and_alias")
    return typed
        .template operator()<schema_inv_duplicate_canonical_and_alias::Schema>();
  if (id == "schema_inv_float_for_int")
    return typed.template operator()<schema_inv_float_for_int::Schema>();
  if (id == "schema_inv_int_for_bool")
    return typed.template operator()<schema_inv_int_for_bool::Schema>();
  if (id == "schema_inv_missing_required")
    return typed.template operator()<schema_inv_missing_required::Schema>();
  if (id == "schema_inv_negative_for_uint64")
    return typed.template operator()<schema_inv_negative_for_uint64::Schema>();
  if (id == "schema_inv_string_for_int")
    return typed.template operator()<schema_inv_string_for_int::Schema>();
  if (id == "schema_inv_unknown_member")
    return typed.template operator()<schema_inv_unknown_member::Schema>();
  if (id == "toml_array_of_tables")
    return typed.template operator()<toml_array_of_tables::Schema>();
  if (id == "toml_special_keys_and_tables")
    return typed.template operator()<toml_special_keys_and_tables::Schema>();
  if (id == "wire_bson_array_0")
    return wire.template operator()<wire_bson_array_0::Reader>();
  if (id == "wire_bson_array_1")
    return wire.template operator()<wire_bson_array_1::Reader>();
  if (id == "wire_bson_array_2")
    return wire.template operator()<wire_bson_array_2::Reader>();
  if (id == "wire_bson_boolean_0")
    return wire.template operator()<wire_bson_boolean_0::Reader>();
  if (id == "wire_bson_document_0")
    return wire.template operator()<wire_bson_document_0::Reader>();
  if (id == "wire_bson_document_1")
    return wire.template operator()<wire_bson_document_1::Reader>();
  if (id == "wire_bson_document_2")
    return wire.template operator()<wire_bson_document_2::Reader>();
  if (id == "wire_bson_document_3")
    return wire.template operator()<wire_bson_document_3::Reader>();
  if (id == "wire_cbor_trailing_byte")
    return wire.template operator()<wire_cbor_trailing_byte::Reader>();
  if (id == "wire_cbor_truncated_array")
    return wire.template operator()<wire_cbor_truncated_array::Reader>();
  if (id == "wire_cbor_truncated_string")
    return wire.template operator()<wire_cbor_truncated_string::Reader>();
  if (id == "wire_flexbuffers_empty")
    return wire.template operator()<wire_flexbuffers_empty::Reader>();
  if (id == "wire_flexbuffers_invalid_root_offset")
    return wire
        .template operator()<wire_flexbuffers_invalid_root_offset::Reader>();
  if (id == "wire_flexbuffers_truncated")
    return wire.template operator()<wire_flexbuffers_truncated::Reader>();
  if (id == "wire_json_n_array_1_true_without_comma")
    return wire
        .template operator()<wire_json_n_array_1_true_without_comma::Reader>();
  if (id == "wire_json_n_array_unclosed")
    return wire.template operator()<wire_json_n_array_unclosed::Reader>();
  if (id == "wire_json_n_number_0_1_2")
    return wire.template operator()<wire_json_n_number_0_1_2::Reader>();
  if (id == "wire_json_n_object_trailing_comma")
    return wire.template operator()<wire_json_n_object_trailing_comma::Reader>();
  if (id == "wire_json_n_object_unquoted_key")
    return wire.template operator()<wire_json_n_object_unquoted_key::Reader>();
  if (id == "wire_json_n_string_1_surrogate_then_escape")
    return wire.template
    operator()<wire_json_n_string_1_surrogate_then_escape::Reader>();
  if (id == "wire_json_n_string_unescaped_newline")
    return wire
        .template operator()<wire_json_n_string_unescaped_newline::Reader>();
  if (id == "wire_json_n_structure_trailing")
    return wire.template operator()<wire_json_n_structure_trailing::Reader>();
  if (id == "wire_msgpack_never_used_c1")
    return wire.template operator()<wire_msgpack_never_used_c1::Reader>();
  if (id == "wire_msgpack_trailing_byte")
    return wire.template operator()<wire_msgpack_trailing_byte::Reader>();
  if (id == "wire_msgpack_truncated_map")
    return wire.template operator()<wire_msgpack_truncated_map::Reader>();
  if (id == "wire_toml_array_double_comma_01")
    return wire.template operator()<wire_toml_array_double_comma_01::Reader>();
  if (id == "wire_toml_array_double_comma_02")
    return wire.template operator()<wire_toml_array_double_comma_02::Reader>();
  if (id == "wire_toml_array_extend_defined_aot")
    return wire
        .template operator()<wire_toml_array_extend_defined_aot::Reader>();
  if (id == "wire_toml_array_extending_table")
    return wire.template operator()<wire_toml_array_extending_table::Reader>();
  if (id == "wire_toml_array_missing_separator_01")
    return wire
        .template operator()<wire_toml_array_missing_separator_01::Reader>();
  if (id == "wire_toml_array_missing_separator_02")
    return wire
        .template operator()<wire_toml_array_missing_separator_02::Reader>();
  if (id == "wire_toml_array_no_close_01")
    return wire.template operator()<wire_toml_array_no_close_01::Reader>();
  if (id == "wire_toml_array_no_close_02")
    return wire.template operator()<wire_toml_array_no_close_02::Reader>();
  if (id == "wire_yaml_unterminated_flow")
    return wire.template operator()<wire_yaml_unterminated_flow::Reader>();
  if (id == "wire_yaml_unterminated_quote")
    return wire.template operator()<wire_yaml_unterminated_quote::Reader>();
  if (id == "yaml_non_finite_floats")
    return typed.template operator()<yaml_non_finite_floats::Schema>();
  std::cerr << "unknown case_id: " << id << "\n";
  return 1;
}

}  // namespace matrix_cases
