// openiris_outputs_gen: turns output definition files (docs/outputs/**/*.json, PLUGINS-SPEC 11.1)
// into C++ types (PLUGINS-SPEC 3.10), as ROS turns .msg files into headers.
//
//   openiris_outputs_gen <header.hpp> <source.cpp> <header as included> <list function> [--plugin]
//                        <definitions folder>...
//
// Every definition becomes a struct in namespace oi::out (oi::out::<library> for libraries other
// than oi/), named from its ID after the library: oi/pupil/center → oi::out::PupilCenter,
// mediapipe/face/detection → oi::out::mediapipe::FaceDetection. It has its ID, scope, kind and hash,
// and def(), its description at run time, registered with the core's catalog the first time it's
// used (PLUGINS-SPEC 18.10). Only a measure has members, its fields: a model (oi/eye/model →
// oi::out::EyeModel) is kept by the core as JSON, never in the sample, and its fields only describe
// that JSON (PLUGINS-SPEC 3.3); an image or a region is handed on for one frame. What an output is
// is its definition's "kind", never its ID (PLUGINS-SPEC 25.2). The list function returns every
// definition of the files, for the core's catalog (the core's) or a module's registration when it
// loads (a plugin's: --plugin, which may not define oi/ outputs). The files are written only when
// their content changes, so a rebuild doesn't recompile what includes them for nothing.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

struct Definition {
  fs::path file;
  std::string text;
  Json json;
  std::string library;    // "oi"
  std::string type_name;  // "PupilCenter"
  std::string ns;         // "oi::out" or a plugin's, "oi::out::smoothing"
  std::uint64_t hash = 0;
  std::string kind;       // "Measure", "Model", "Image", "Region" (OutputKind)
};

[[noreturn]] void fail(const Definition& d, const std::string& message) {
  throw std::runtime_error(d.file.string() + ": " + message);
}

std::string camel(const std::string& s) {
  std::string out;
  bool up = true;
  for (char c : s) {
    if (c == '/' || c == '_' || c == '-') {
      up = true;
      continue;
    }
    out += up ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
    up = false;
  }
  return out;
}

/// True if `id` has an output ID's form (PLUGINS-SPEC 25.2): two or three parts between slashes, each of lowercase
/// letters, digits and underscores. The same rule as the core's output_id_formed (families.hpp), which this tool
/// can't link: it is built before the core.
bool output_id(const std::string& id) {
  int parts = 1;
  std::size_t length = 0;
  for (char c : id) {
    if (c == '/') {
      if (length == 0) return false;
      ++parts;
      length = 0;
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
      ++length;
    } else {
      return false;
    }
  }
  return length > 0 && (parts == 2 || parts == 3);
}

bool identifier(const std::string& s) {
  if (s.empty() || std::isdigit(static_cast<unsigned char>(s[0]))) return false;
  return std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

/// True if `s` is a C++ keyword a lowercase name could be.
bool reserved(const std::string& s) {
  static const std::set<std::string> words = {"auto", "bool", "break", "case", "char", "class", "const", "default",
                                              "delete", "do", "double", "else", "enum", "float", "for", "if", "int",
                                              "long", "new", "operator", "private", "public", "return", "short",
                                              "signed", "sizeof", "static", "struct", "switch", "template", "this",
                                              "union", "unsigned", "using", "virtual", "void", "while"};
  return words.count(s) != 0;
}

std::string member(const Definition& d, const std::string& id) {
  if (!identifier(id)) fail(d, "field id \"" + id + "\" isn't a valid name (letters, digits, _)");
  return reserved(id) ? id + "_" : id;
}

std::uint64_t fnv1a(const std::string& s) {
  std::uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ull;
  }
  return h;
}

std::string quoted(const std::string& s) {
  return Json(s).dump();  // a valid C++ string literal for plain text (escapes quotes and backslashes)
}

/// The room a sized field has, as C++ text: a number, or {"setting", "default", "capacity"}, the capacity a number or "lights" (the rig's
/// limit, kMaxLights: a list with an item per light).
std::string capacity_text(const Definition& d, const Json& field, const char* key) {
  if (!field.contains(key)) fail(d, "field \"" + field.value("id", "") + "\" needs \"" + key + "\"");
  const Json& v = field[key];
  if (v.is_number_integer()) return std::to_string(v.get<int>());
  if (v.is_object() && v.contains("capacity")) {
    if (v["capacity"].is_number_integer()) return std::to_string(v["capacity"].get<int>());
    if (v["capacity"].is_string() && v["capacity"].get<std::string>() == "lights") return "kMaxLights";
  }
  fail(d, "field \"" + field.value("id", "") + "\": \"" + key +
              "\" set by a setting needs a \"capacity\": the most a sample has room for (a number, or \"lights\")");
}

const char* field_type_enum(const std::string& t) {
  if (t == "number") return "Number";
  if (t == "label") return "Label";
  if (t == "point") return "Point";
  if (t == "vector3") return "Vector3";
  if (t == "quaternion") return "Quaternion";
  if (t == "euler") return "Euler";
  if (t == "ellipse") return "Ellipse";
  if (t == "radial") return "Radial";
  if (t == "vector") return "Vector";
  if (t == "polygon") return "Polygon";
  if (t == "list") return "List";
  return nullptr;
}

/// The columns a field of type `t` has, as the paths `units` and `signs` name them: "" for a field of one
/// column, "x" for a point's, "center.y" for an ellipse's. A radial, a polygon or a list's count is a column
/// with no unit and no sign, so it is not named. A list has the columns of its items' fields.
std::vector<std::string> parts_of(const std::string& t) {
  if (t == "number" || t == "label") return {""};
  if (t == "point") return {"x", "y"};
  if (t == "vector3") return {"x", "y", "z"};
  if (t == "quaternion") return {"w", "x", "y", "z"};
  if (t == "euler") return {"z", "y", "x"};
  if (t == "ellipse") return {"center.x", "center.y", "major", "minor", "angle"};
  if (t == "radial") return {"origin.x", "origin.y", "radii"};
  if (t == "vector") return {"values"};
  if (t == "polygon") return {"points.x", "points.y"};
  return {};
}

/// What a measure's field must say (docs/outputs/README.md): its `units`, a string for every column or an object by
/// part, and a `signs` entry for every column, a string for a one-column field or an object by part, each "+ <the
/// direction the value grows toward>" or "none". Nothing is assumed: a column with no sign is refused, so a sign
/// can't be left to the reader's guess.
void check_field(const Definition& d, const Json& f) {
  const std::string id = f.value("id", "");
  const std::string t = f.value("type", "");
  if (t == "list") {
    for (const auto& i : f.at("item")) check_field(d, i);
    return;
  }
  const auto parts = parts_of(t);
  auto known = [&](const std::string& key) {
    return std::find(parts.begin(), parts.end(), key) != parts.end() ||
           std::any_of(parts.begin(), parts.end(), [&](const std::string& p) { return p.substr(0, p.find('.')) == key; });
  };
  if (f.contains("units")) {
    const Json& u = f["units"];
    if (u.is_object()) {
      for (const auto& [key, value] : u.items()) {
        if (!value.is_string() || !known(key) || key.empty()) fail(d, "field \"" + id + "\": units has \"" + key + "\", which isn't a part of a " + t + " (" + (parts.empty() ? std::string("none") : parts.front()) + "…)");
      }
    } else if (!u.is_string()) {
      fail(d, "field \"" + id + "\": units is a string, or an object by part");
    }
  }
  if (!f.contains("signs")) fail(d, "field \"" + id + "\" needs \"signs\": what each column's sign says (\"+ right\", \"none\")");
  const Json& sg = f["signs"];
  auto sign_ok = [&](const Json& v) {
    return v.is_string() && (v.get<std::string>() == "none" || (v.get<std::string>().rfind("+ ", 0) == 0 && v.get<std::string>().size() > 2));
  };
  if (parts.size() == 1 && parts[0].empty()) {
    if (!sign_ok(sg)) fail(d, "field \"" + id + "\": signs is \"none\" or \"+ <direction>\"");
    return;
  }
  if (!sg.is_object()) fail(d, "field \"" + id + "\": signs is an object with one entry for each of " + std::to_string(parts.size()) + " columns");
  for (const auto& p : parts) {
    if (!sg.contains(p) || !sign_ok(sg[p])) fail(d, "field \"" + id + "\": signs needs \"" + p + "\": \"none\" or \"+ <direction>\"");
  }
  for (const auto& [key, value] : sg.items()) {
    if (std::find(parts.begin(), parts.end(), key) == parts.end()) fail(d, "field \"" + id + "\": signs has \"" + key + "\", which isn't a column of a " + t);
  }
}

/// The C++ type of a field. Lists declare their item struct first, into `before`.
std::string cpp_type(const Definition& d, const Json& f, std::string& before, const std::string& indent) {
  const std::string t = f.value("type", "");
  if (t == "number") return "double";
  if (t == "label") return "Label";
  if (t == "point") return "Point";
  if (t == "vector3") return "Vec3";
  if (t == "quaternion") return "Quaternion";
  if (t == "euler") return "Euler";
  if (t == "ellipse") return "Ellipse";
  if (t == "radial") return "Radial<" + capacity_text(d, f, "length") + ">";
  if (t == "vector") return "Vector<" + capacity_text(d, f, "length") + ">";
  if (t == "polygon") return "Polygon<" + capacity_text(d, f, "max") + ">";
  if (t == "list") {
    const std::string item = camel(f.at("id").get<std::string>()) + "Item";
    std::string body = indent + "struct " + item + " {\n";
    for (const auto& i : f.at("item")) {
      if (i.value("type", "") == "list") fail(d, "a list inside a list isn't supported");
      std::string unused;
      body += indent + "  " + cpp_type(d, i, unused, indent + "  ") + " " + member(d, i.at("id")) +
              (i.value("type", "") == "number" ? " = kNaN" : i.value("type", "") == "label" ? " = kNoLabel" : "") + ";";
      if (i.contains("units")) body += "  ///< " + (i["units"].is_string() ? i["units"].get<std::string>() : i["units"].dump());
      body += "\n";
    }
    body += indent + "};\n";
    before += body;
    return "List<" + item + ", " + capacity_text(d, f, "max") + ">";
  }
  fail(d, "field \"" + f.value("id", "") + "\" has type \"" + t + "\", which a measure can't have");
}

/// Code that describes one field (a FieldDef named `var`), for def().
void describe_field(const Definition& d, const Json& f, const std::string& owner, const std::string& var,
                    const std::string& indent, std::ostringstream& out) {
  const std::string t = f.value("type", "");
  const std::string m = member(d, f.at("id"));
  out << indent << "FieldDef " << var << ";\n";
  out << indent << var << ".id = " << quoted(f.at("id")) << ";\n";
  out << indent << var << ".name = " << quoted(f.value("name", f.at("id").get<std::string>())) << ";\n";
  if (f.contains("units") && f["units"].is_object()) {
    for (const auto& [part, unit] : f["units"].items()) {
      out << indent << var << ".part_units[" << quoted(part) << "] = " << quoted(unit.get<std::string>()) << ";\n";
    }
  } else {
    out << indent << var << ".units = " << quoted(f.value("units", "")) << ";\n";
  }
  if (f.contains("signs")) {
    if (f["signs"].is_object()) {
      for (const auto& [part, sign] : f["signs"].items()) {
        out << indent << var << ".signs[" << quoted(part) << "] = " << quoted(sign.get<std::string>()) << ";\n";
      }
    } else {
      out << indent << var << ".signs[\"\"] = " << quoted(f["signs"].get<std::string>()) << ";\n";
    }
  }
  out << indent << var << ".type = FieldType::" << field_type_enum(t) << ";\n";
  if (f.contains("monitor")) {
    if (!f["monitor"].is_boolean()) fail(d, "field \"" + f.at("id").get<std::string>() + "\": \"monitor\" is true or false");
    if (!f["monitor"].get<bool>()) out << indent << var << ".monitor = false;\n";
  }
  out << indent << var << ".offset = offsetof(" << owner << ", " << m << ");\n";
  if (t == "radial" || t == "vector" || t == "polygon" || t == "list") {
    const std::string ft = "decltype(" + owner + "::" + m + ")";
    const char* data = t == "radial"    ? "radii"
                       : t == "vector"  ? "values"
                       : t == "polygon" ? "points"
                                        : "items";
    const char* size_key = t == "radial" || t == "vector" ? "length" : "max";
    out << indent << var << ".capacity = " << capacity_text(d, f, size_key) << ";\n";
    if (f.value("small", false)) {
      if (t != "vector") fail(d, "field \"" + f.at("id").get<std::string>() + "\": \"small\" is for a vector");
      out << indent << var << ".small = true;\n";
    }
    if (f[size_key].is_object() && f[size_key].contains("setting")) {
      out << indent << var << ".size_setting = " << quoted(f[size_key]["setting"].get<std::string>()) << ";\n";
      if (f[size_key].contains("default")) {
        out << indent << var << ".size_default = " << f[size_key]["default"].get<int>() << ";\n";
      } else {
        out << indent << var << ".size_default = " << var << ".capacity;\n";
      }
    }
    if (f.contains("by_light")) {
      if (t != "list") fail(d, "field \"" + f.at("id").get<std::string>() + "\": \"by_light\" is for a list");
      const Json& b = f["by_light"];
      if (!b.is_object() || !b.contains("setting") || !b.contains("value") || !f[size_key].is_object() || !f[size_key].contains("setting")) {
        fail(d, "field \"" + f.at("id").get<std::string>() + "\": \"by_light\" is {\"setting\", \"value\"} (the setting of the producing step that says the lights are known) and the list's \"max\" is set by a setting");
      }
      out << indent << var << ".by_light_setting = " << quoted(b["setting"].get<std::string>()) << ";\n";
      out << indent << var << ".by_light_value = " << quoted(b["value"].get<std::string>()) << ";\n";
    }
    out << indent << var << ".count_offset = offsetof(" << ft << ", count);\n";
    out << indent << var << ".data_offset = offsetof(" << ft << ", " << data << ");\n";
    if (t == "list") {
      const std::string item = owner + "::" + camel(f.at("id").get<std::string>()) + "Item";
      out << indent << var << ".item_size = sizeof(" << item << ");\n";
      int k = 0;
      for (const auto& i : f.at("item")) {
        const std::string iv = var + "_" + std::to_string(k++);
        out << indent << "{\n";
        describe_field(d, i, item, iv, indent + "  ", out);
        out << indent << "  " << var << ".items.push_back(std::move(" << iv << "));\n";
        out << indent << "}\n";
      }
    }
  }
  if (t == "label" && f.contains("values")) {
    for (const auto& v : f["values"]) out << indent << var << ".values.push_back(" << quoted(v.get<std::string>()) << ");\n";
  }
}

void write_if_changed(const fs::path& path, const std::string& content) {
  {
    std::ifstream in(path, std::ios::binary);
    if (in) {
      std::ostringstream old;
      old << in.rdbuf();
      if (old.str() == content) return;
    }
  }
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << content;
  if (!out) throw std::runtime_error("can't write " + path.string());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::cerr << "usage: openiris_outputs_gen <header.hpp> <source.cpp> <header as included> <list function> [--plugin] "
                 "<definitions folder>...\n";
    return 2;
  }
  const std::string include = argv[3];
  const std::string list_function = argv[4];
  int first_folder = 5;
  bool plugin = false;
  if (argc > 5 && std::string(argv[5]) == "--plugin") {
    plugin = true;
    first_folder = 6;
  }
  try {
    std::vector<Definition> defs;
    std::set<std::string> ids;
    std::set<std::string> types;
    for (int a = first_folder; a < argc; ++a) {
      std::vector<fs::path> files;
      for (const auto& e : fs::recursive_directory_iterator(argv[a])) {
        if (e.is_regular_file() && e.path().extension() == ".json") files.push_back(e.path());
      }
      std::sort(files.begin(), files.end());
      for (const auto& file : files) {
        Definition d;
        d.file = file;
        std::ifstream in(file, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        d.text = text.str();
        d.json = Json::parse(d.text);
        const std::string kind = d.json.value("kind", "");
        if (kind == "measure") d.kind = "Measure";
        else if (kind == "model") d.kind = "Model";
        else if (kind == "image") d.kind = "Image";
        else if (kind == "region") d.kind = "Region";
        else fail(d, "\"kind\" must be measure, model, image or region");
        const std::string id = d.json.at("id");
        if (!ids.insert(id).second) fail(d, "another file already defines " + id);
        // The form of an ID (PLUGINS-SPEC 25.2), whatever the output's kind. That its family is a declared one is
        // checked when it is registered (the families are declared in code, families.hpp).
        if (!output_id(id)) {
          fail(d, "the id \"" + id + "\" is not <library>/<family> or <library>/<family>/<what>, each part lowercase letters, digits and underscores");
        }
        const auto slash = id.find('/');
        d.library = id.substr(0, slash);
        if (plugin && d.library == "oi") fail(d, "oi/ outputs are the core's (docs/outputs/oi): a plugin defines its own library");
        d.type_name = camel(id.substr(slash + 1));
        d.ns = d.library == "oi" ? "oi::out" : "oi::out::" + d.library;
        // The library is a C++ namespace and the rest a type's name: neither starts with a digit, the library is no
        // keyword, and no two IDs of these files make the same type (x/a_b and x/a/b would).
        if (!identifier(d.library) || reserved(d.library) || !identifier(d.type_name)) {
          fail(d, "the id \"" + id + "\" gives the C++ type " + d.ns + "::" + d.type_name +
                      ", which is not a name: a library and a family start with a letter or an underscore, and a library is not a C++ keyword");
        }
        if (!types.insert(d.ns + "::" + d.type_name).second) {
          fail(d, "the id \"" + id + "\" gives the C++ type " + d.ns + "::" + d.type_name + ", which another definition of these files gives too");
        }
        // Only a measure has a scope of its own, and fields: a model is one per profile (its values
        // per eye when they differ), an image or a region the core hands on.
        const bool fields = d.kind == "Measure";
        const std::string scope = fields ? d.json.value("scope", "") : "frame";
        if (scope != "view" && scope != "eye" && scope != "frame") fail(d, "\"scope\" must be view, eye or frame");
        if (fields) {
          for (const auto& f : d.json.at("fields")) check_field(d, f);
        }
        d.hash = fnv1a(Json{{"fields", d.json.at("fields")}, {"scope", scope}}.dump());
        if (d.text.find(")oijson\"") != std::string::npos) fail(d, "contains the text )oijson\"");
        defs.push_back(std::move(d));
      }
    }
    std::sort(defs.begin(), defs.end(), [](const Definition& a, const Definition& b) {
      return a.json.at("id").get<std::string>() < b.json.at("id").get<std::string>();
    });

    std::ostringstream h;
    h << "// Generated from the output definitions by openiris_outputs_gen (src/core/gen). Don't edit:\n"
         "// change the definition files instead (PLUGINS-SPEC 3.10, 11.1).\n"
         "#pragma once\n\n#include <cstdint>\n#include <vector>\n\n#include \"openiris/output_types.hpp\"\n";
    std::ostringstream c;
    c << "// Generated from the output definitions by openiris_outputs_gen (src/core/gen). Don't edit.\n"
         "#include \"" << include << "\"\n\n#include <cstddef>\n#include <new>\n#include <type_traits>\n#include <utility>\n"
         "#include <vector>\n\n#include \"openiris/output_store.hpp\"\n";

    std::string open_ns;
    for (std::size_t i = 0; i < defs.size(); ++i) {
      const Definition& d = defs[i];
      const std::string id = d.json.at("id");
      if (d.ns != open_ns) {
        if (!open_ns.empty()) {
          h << "\n}  // namespace " << open_ns << "\n";
          c << "\n}  // namespace " << open_ns << "\n";
        }
        h << "\nnamespace " << d.ns << " {\n";
        c << "\nnamespace " << d.ns << " {\n";
        open_ns = d.ns;
      }
      const bool fields = d.kind == "Measure";
      const std::string scope = fields ? d.json.at("scope").get<std::string>() : "frame";
      std::string nested;
      std::ostringstream members;
      for (const auto& f : fields ? d.json.at("fields") : Json::array()) {
        const std::string t = cpp_type(d, f, nested, "  ");
        members << "  " << t << " " << member(d, f.at("id"))
                << (f.value("type", "") == "number" ? " = kNaN" : f.value("type", "") == "label" ? " = kNoLabel" : "") << ";";
        if (f.contains("units")) members << "  ///< " << (f["units"].is_string() ? f["units"].get<std::string>() : f["units"].dump());
        members << "\n";
      }
      std::string about = d.json.value("user", "");
      std::replace(about.begin(), about.end(), '\n', ' ');
      h << "\n/// " << d.json.value("name", id) << " (" << id << "): " << about << "\n";
      h << "struct " << d.type_name << " {\n";
      h << "  static constexpr const char* kId = " << quoted(id) << ";\n";
      h << "  static constexpr Scope kScope = Scope::" << (scope == "view" ? "View" : scope == "eye" ? "Eye" : "Frame") << ";\n";
      h << "  /// What it is (PLUGINS-SPEC 3): only a measure is in the sample.\n";
      h << "  static constexpr OutputKind kKind = OutputKind::" << d.kind << ";\n";
      char hash[32];
      std::snprintf(hash, sizeof hash, "0x%016llxull", static_cast<unsigned long long>(d.hash));
      h << "  static constexpr std::uint64_t kHash = " << hash << ";\n";
      h << "  /// Its definition, as registered with the core's catalog (its index there).\n";
      h << "  static const OutputDef& def();\n";
      h << "  /// Its definition as the file says, not registered (OutputCatalog::add).\n";
      h << "  static OutputDef make();\n";
      if (!nested.empty()) h << "\n" << nested << "\n";
      h << members.str() << "};\n";

      c << "\nconst OutputDef& " << d.type_name << "::def() {\n";
      c << "  static const OutputDef& d = ::oi::register_output(make());\n";
      c << "  return d;\n}\n";
      c << "\nOutputDef " << d.type_name << "::make() {\n";
      c << "  {\n";
      c << "    OutputDef o;\n";
      c << "    o.id = kId;\n";
      c << "    o.name = " << quoted(d.json.value("name", id)) << ";\n";
      c << "    o.quality = " << quoted(d.json.value("quality", "")) << ";\n";
      c << "    o.scope = kScope;\n    o.size = sizeof(" << d.type_name << ");\n    o.align = alignof(" << d.type_name
        << ");\n    o.hash = kHash;\n";
      c << "    o.init = [](void* p) { ::new (p) " << d.type_name << "{}; };\n";
      c << "    o.json = R\"oijson(" << d.text << ")oijson\";\n";
      c << "    o.kind = OutputKind::" << d.kind << ";\n";
      int k = 0;
      for (const auto& f : fields ? d.json.at("fields") : Json::array()) {
        const std::string var = "f" + std::to_string(k++);
        c << "    {\n";
        describe_field(d, f, d.type_name, var, "      ", c);
        c << "      o.fields.push_back(std::move(" << var << "));\n";
        c << "    }\n";
      }
      c << "    return o;\n  }\n}\n";
      c << "static_assert(std::is_trivially_copyable_v<" << d.type_name << "> && std::is_standard_layout_v<" << d.type_name
        << ">);\n";
    }
    if (!open_ns.empty()) {
      h << "\n}  // namespace " << open_ns << "\n";
      c << "\n}  // namespace " << open_ns << "\n";
    }
    h << "\n/// Every definition of these files, not registered: for the core's catalog, or a module's\n"
      << "/// registration when it loads (PLUGINS-SPEC 18.10).\n"
      << "std::vector<::oi::OutputDef> " << list_function << "();\n";
    c << "\nstd::vector<::oi::OutputDef> " << list_function << "() {\n  std::vector<::oi::OutputDef> all;\n";
    for (const auto& d : defs) c << "  all.push_back(" << d.ns << "::" << d.type_name << "::make());\n";
    c << "  return all;\n}\n";

    write_if_changed(argv[1], h.str());
    write_if_changed(argv[2], c.str());
  } catch (const std::exception& e) {
    std::cerr << "openiris_outputs_gen: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
