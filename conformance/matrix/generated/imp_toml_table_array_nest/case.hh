#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_nest {

using namespace hosq;
namespace t = hosq::types;

struct Schema_albums_0_Elem_1_songs_1_Elem_2 {
  hosq::Optional<"name", t::String> name_0;
};

struct Schema_albums_0_Elem_1 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<
      "songs",
      t::Array<
          Elem<scan::object | decode::to<Schema_albums_0_Elem_1_songs_1_Elem_2> |
                   store::assign,
               encode::value>>>
      songs_1;
};

struct Schema {
  hosq::Optional<
      "albums", t::Array<Elem<scan::object | decode::to<Schema_albums_0_Elem_1> |
                                  store::assign,
                              encode::value>>>
      albums_0;
};

}  // namespace matrix_cases::imp_toml_table_array_nest
