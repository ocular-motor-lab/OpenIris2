#include "openiris/output_store.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "openiris/plugin.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/settings.hpp"
#include "openiris/families.hpp"

namespace oi {

const char* to_string(Scope scope) {
  switch (scope) {
    case Scope::View: return "view";
    case Scope::Eye: return "eye";
    case Scope::Frame: return "frame";
  }
  return "view";
}

const char* to_string(FieldType type) {
  switch (type) {
    case FieldType::Number: return "number";
    case FieldType::Label: return "label";
    case FieldType::Point: return "point";
    case FieldType::Vector3: return "vector3";
    case FieldType::Quaternion: return "quaternion";
    case FieldType::Euler: return "euler";
    case FieldType::Ellipse: return "ellipse";
    case FieldType::Radial: return "radial";
    case FieldType::Vector: return "vector";
    case FieldType::Polygon: return "polygon";
    case FieldType::List: return "list";
  }
  return "number";
}

// ---- Catalog ----

OutputClash::OutputClash(const std::string& what) : NameRefused(what) {}
OutputClash::~OutputClash() = default;

OutputCatalog& OutputCatalog::instance() {
  static OutputCatalog catalog;
  return catalog;
}

OutputCatalog::OutputCatalog() {
  // The core's own first, so they keep the same indexes whatever loads after them. Checked as any other is when it
  // registers (PLUGINS-SPEC 25.7): one whose family is not declared is a mistake in the core, and whatever first asks for
  // the catalog says so.
  for (OutputDef& d : oi_core_output_definitions()) {
    if (std::string why = output_id_problem(d.id); !why.empty()) throw OutputClash(why);
    d.index = static_cast<int>(items_.size());
    by_id_.emplace(d.id, d.index);
    items_.push_back({std::make_unique<OutputDef>(std::move(d)), "core", false});
  }
}

namespace {

std::string field_list(const OutputDef& d) {
  std::string s;
  for (const auto& f : d.fields) s += (s.empty() ? "" : ", ") + f.id;
  return s.empty() ? "no fields" : "fields " + s;
}

}  // namespace

std::string OutputCatalog::clash(const OutputDef& def, const std::string& source, bool family) const {
  const auto it = by_id_.find(def.id);
  if (it != by_id_.end()) {
    const Item& there = items_[static_cast<std::size_t>(it->second)];
    if (there.def->hash != def.hash) {
      return def.id + " is defined differently by " + there.source + " (" + field_list(*there.def) + ") and " + source +
             " (" + field_list(def) + ")";
    }
    // The same output. One that so far was only read back from data has not been asked its family: what defines it is.
    if (!(family && there.carried)) return {};
  } else if (source != "core" && def.id.rfind("oi/", 0) == 0) {
    return def.id + ": " + source + " can't define an oi/ output (that library is the core's)";
  }
  // Its ID is an output's (PLUGINS-SPEC 25.7): the form, with slashes, so it is never a component's (those have dots), and
  // a family that is declared.
  if (std::string why = output_id_problem(def.id, family); !why.empty()) return source + " defines " + why;
  return {};
}

std::string OutputCatalog::problems(const std::vector<OutputDef>& defs, const std::string& source, bool family) const {
  std::string all;
  for (const auto& d : defs) {
    if (const std::string why = clash(d, source, family); !why.empty()) all += (all.empty() ? "" : "; ") + why;
  }
  return all;
}

void OutputCatalog::check(const std::vector<OutputDef>& defs, const std::string& source) const {
  std::lock_guard lock(mutex_);
  if (const std::string why = problems(defs, source, false); !why.empty()) throw OutputClash(why);
}

void OutputCatalog::add(std::vector<OutputDef> defs, const std::string& source) { add(std::move(defs), source, true); }

void OutputCatalog::add_carried(std::vector<OutputDef> defs, const std::string& source) { add(std::move(defs), source, false); }

void OutputCatalog::add(std::vector<OutputDef> defs, const std::string& source, bool family) {
  std::lock_guard lock(mutex_);
  if (const std::string why = problems(defs, source, family); !why.empty()) throw OutputClash(why);
  for (OutputDef& d : defs) {
    if (by_id_.count(d.id) != 0) continue;  // the same output, already there
    d.index = static_cast<int>(items_.size());
    by_id_.emplace(d.id, d.index);
    items_.push_back({std::make_unique<OutputDef>(std::move(d)), source, !family});
  }
}

const OutputDef& OutputCatalog::intern(OutputDef def, const std::string& source) {
  std::lock_guard lock(mutex_);
  if (std::string why = clash(def, source, true); !why.empty()) throw OutputClash(why);
  if (const auto it = by_id_.find(def.id); it != by_id_.end()) return *items_[static_cast<std::size_t>(it->second)].def;
  def.index = static_cast<int>(items_.size());
  by_id_.emplace(def.id, def.index);
  items_.push_back({std::make_unique<OutputDef>(std::move(def)), source, false});
  return *items_.back().def;
}

const OutputDef* OutputCatalog::find(std::string_view id) const {
  std::lock_guard lock(mutex_);
  const auto it = by_id_.find(std::string(id));
  return it == by_id_.end() ? nullptr : items_[static_cast<std::size_t>(it->second)].def.get();
}

const OutputDef* OutputCatalog::at(int index) const {
  std::lock_guard lock(mutex_);
  return index < 0 || index >= static_cast<int>(items_.size()) ? nullptr : items_[static_cast<std::size_t>(index)].def.get();
}

int OutputCatalog::size() const {
  std::lock_guard lock(mutex_);
  return static_cast<int>(items_.size());
}

std::vector<const OutputDef*> OutputCatalog::all() const {
  std::lock_guard lock(mutex_);
  std::vector<const OutputDef*> out;
  out.reserve(items_.size());
  for (const auto& i : items_) out.push_back(i.def.get());
  return out;
}

std::string OutputCatalog::source_of(const OutputDef& def) const {
  std::lock_guard lock(mutex_);
  const auto it = by_id_.find(def.id);
  return it == by_id_.end() ? std::string() : items_[static_cast<std::size_t>(it->second)].source;
}

const OutputDef& register_output(OutputDef def) {
  const std::string source = registering_plugin();  // before the catalog's lock: it takes the loader's
  return OutputCatalog::instance().intern(std::move(def), source);
}

void check_plugin_outputs(const std::vector<OutputDef>& defs, PluginContext& plugin) {
  try {
    OutputCatalog::instance().check(defs, plugin.name);
  } catch (const OutputClash&) {
    plugin.refused = true;
    throw;
  }
}

void register_plugin_outputs(std::vector<OutputDef> defs, PluginContext& plugin) {
  try {
    OutputCatalog::instance().add(std::move(defs), plugin.name);
  } catch (const OutputClash&) {
    plugin.refused = true;
    throw;
  }
}

// ---- Declarations ----

Declarations::Declarations(Settings& settings, std::string prefix, std::string step, int producer, bool analysis)
    : settings_(settings), prefix_(std::move(prefix)), producer_(producer) {
  declaration_.step = std::move(step);
  declaration_.prefix = prefix_;
  declaration_.analysis = analysis;
}

void Declarations::mark(Mark mark) { declaration_.mark = mark; }

void Declarations::mark_procedure(const std::string& id, Mark mark) {
  for (auto& p : declaration_.procedures) {
    if (p.id != id) continue;
    p.mark = mark;
    return;
  }
  throw NameRefused(declaration_.step + " marks the procedure \"" + id + "\", which it has not declared");
}

namespace {

std::string join_lines(const std::vector<std::string>& lines) {
  std::string out;
  for (const auto& l : lines) {
    if (!out.empty()) out += '\n';
    out += l;
  }
  return out;
}

constexpr std::size_t kBlockAlign = 64;  // a cache line: blocks used by different threads never share one

std::size_t round_up(std::size_t n, std::size_t to) { return (n + to - 1) / to * to; }

std::byte* aligned_alloc_bytes(std::size_t n) {
  return static_cast<std::byte*>(::operator new(n, std::align_val_t{kBlockAlign}));
}
void aligned_free_bytes(std::byte* p) { ::operator delete(p, std::align_val_t{kBlockAlign}); }

}  // namespace

LayoutError::LayoutError(std::vector<std::string> problems)
    : std::runtime_error(join_lines(problems)), problems_(std::move(problems)) {}
LayoutError::~LayoutError() = default;

// ---- Layout ----

void AlignedBytesFree::operator()(std::byte* p) const { aligned_free_bytes(p); }

SampleLayout::~SampleLayout() = default;

int SampleLayout::instances(Scope scope) const {
  switch (scope) {
    case Scope::View: return view_count();
    case Scope::Eye: return kEyeCount;
    case Scope::Frame: return 1;
  }
  return 1;
}

namespace {
void init_from_fields(const OutputDef& def, std::byte* value);
}  // namespace

std::shared_ptr<const SampleLayout> SampleLayout::build(const std::vector<ComponentDeclaration>& steps,
                                                         std::vector<Eye> view_eyes, const Connections& connections) {
  const int catalog_size = OutputCatalog::instance().size();
  std::vector<std::string> problems;
  // provided[p]: the outputs producer p provides, by catalog index.
  auto provides = [&](std::size_t p, const OutputDef* def) {
    for (const auto& o : steps[p].provides) {
      if (o.def->index == def->index) return true;
    }
    return false;
  };

  std::shared_ptr<SampleLayout> layout(new SampleLayout());
  layout->view_eyes_ = std::move(view_eyes);
  layout->by_index_.assign(static_cast<std::size_t>(catalog_size), -1);

  // Who provides what: several steps may provide one output (PLUGINS-SPEC 18.6), each once.
  for (std::size_t k = 0; k < steps.size(); ++k) {
    const ComponentDeclaration& p = steps[k];
    layout->producers_.push_back(p.step);
    layout->prefixes_.push_back(p.prefix);
    // A step that reads ahead (PLUGINS-SPEC 23.3): its place among them, a bit in each sample.
    layout->ahead_.push_back(p.reads_ahead && !p.analysis ? layout->ahead_count_++ : -1);
    for (std::size_t a = 0; a < p.provides.size(); ++a) {
      for (std::size_t b = 0; b < a; ++b) {
        if (p.provides[a].def->index == p.provides[b].def->index) {
          problems.push_back(p.step + " provides " + p.provides[a].def->id + " twice");
        }
      }
    }
  }
  // One step in a profile fits each model (PLUGINS-SPEC 3.3): two would replace each other's.
  {
    std::unordered_map<int, std::size_t> fitter;
    for (std::size_t k = 0; k < steps.size(); ++k) {
      for (const auto& o : steps[k].provides) {
        if (o.def->kind != OutputKind::Model) continue;
        const auto [it, first] = fitter.emplace(o.def->index, k);
        if (!first && it->second != k) {
          problems.push_back(steps[it->second].step + " and " + steps[k].step + " both fit " + o.def->name + " (" +
                             o.def->id + "): one step in a profile fits a model");
        }
      }
    }
  }
  // What each input reads (PLUGINS-SPEC 18.3, 18.9): a step before it that provides its ID.
  std::vector<std::vector<int>> from(steps.size());
  for (std::size_t k = 0; k < steps.size(); ++k) {
    const ComponentDeclaration& p = steps[k];
    for (std::size_t i = 0; i < p.inputs.size(); ++i) {
      const auto& in = p.inputs[i];
      int c = kAny;
      if (k < connections.size() && i < connections[k].size()) c = connections[k][i];
      if (c == kAny) {
        c = kUnconnected;
        // From earlier frames (a model, or a sample before): any step that provides it, one after it too.
        for (std::size_t q = 0; q < (in.from_before() ? steps.size() : k); ++q) {
          if (q != k && provides(q, in.def)) {
            c = static_cast<int>(q);
            break;
          }
        }
        if (c == kUnconnected && provides(k, in.def)) {
          problems.push_back(p.step + " reads " + in.def->id + ", which it provides itself");
          c = -3;
        }
        if (c == kUnconnected) {
          // Something after it provides it: say so, rather than that nothing does.
          for (std::size_t q = k + 1; q < steps.size(); ++q) {
            if (provides(q, in.def)) {
              problems.push_back(p.step + (in.required ? " needs " : " can use ") + in.def->id + ", but " +
                                 steps[q].step + ", which provides it, runs after it");
              c = -3;  // reported
              break;
            }
          }
        }
      } else if (c >= 0) {
        const auto q = static_cast<std::size_t>(c);
        if (q >= steps.size() || !provides(q, in.def)) {
          problems.push_back(p.step + " reads " + in.def->id + " from " +
                             (q < steps.size() ? steps[q].step : "step " + std::to_string(c)) + ", which doesn't provide it");
          c = -3;
        } else if (q == k) {
          problems.push_back(p.step + " reads " + in.def->id + ", which it provides itself");
          c = -3;
        } else if (q > k && !in.from_before()) {
          problems.push_back(p.step + " reads " + in.def->id + " from " + steps[q].step + ", which runs after it");
          c = -3;
        }
      }
      if (c == kUnconnected && in.required) {
        problems.push_back(p.step + " needs " + in.def->id + ": no step in the profile provides it");
      }
      // A delay goes along connections (PLUGINS-SPEC 23.4): a step of the live path can't read
      // what a step that reads ahead gives later.
      if (c >= 0 && in.def->in_sample() && layout->ahead_[static_cast<std::size_t>(c)] >= 0 && layout->ahead_[k] < 0 &&
          !p.analysis) {
        problems.push_back(p.step + " reads " + in.def->id + " from " + steps[static_cast<std::size_t>(c)].step +
                           ", which reads ahead: its outputs come later, and a step of the live path can't wait for them");
        c = kRefused;
      }
      from[k].push_back(c >= 0 ? c : kUnconnected);
    }
  }
  if (layout->ahead_count_ > kMaxAhead) {
    problems.push_back(std::to_string(layout->ahead_count_) + " steps read ahead: at most " + std::to_string(kMaxAhead));
  }
  if (!problems.empty()) throw LayoutError(std::move(problems));

  // Slots in the order steps run, then the order each declared its outputs. Each instance: a
  // 16-byte header, then the value (alignment 8 at most), rounded to 16.
  std::size_t offset = 0;
  std::vector<std::vector<int>> entry_of(steps.size());  // producer, its k-th output → entry
  for (std::size_t k = 0; k < steps.size(); ++k) {
    layout->output_base_.push_back(static_cast<int>(layout->outputs_.size()));
    for (const auto& o : steps[k].provides) {
      if (!o.def->in_sample()) {  // a model (ModelStore), an image or a region: never in the sample, no slot
        layout->outputs_.push_back(-1);
        entry_of[k].push_back(-1);
        continue;
      }
      if (o.def->align > alignof(SlotHeader)) throw std::logic_error(o.def->id + ": alignment above 8 isn't supported");
      Entry e;
      e.def = o.def;
      e.producer = static_cast<int>(k);
      e.analysis = steps[k].analysis;
      e.ahead = layout->ahead_[k];
      e.count = layout->instances(o.def->scope);
      e.stride = round_up(sizeof(SlotHeader) + o.def->size, 16);
      e.offset = offset;
      offset += e.stride * static_cast<std::size_t>(e.count);
      const int index = static_cast<int>(layout->entries_.size());
      int& first = layout->by_index_[static_cast<std::size_t>(o.def->index)];
      if (first < 0) first = index;
      layout->outputs_.push_back(index);
      entry_of[k].push_back(index);
      layout->entries_.push_back(e);
    }
  }
  for (std::size_t k = 0; k < steps.size(); ++k) {
    layout->input_base_.push_back(static_cast<int>(layout->inputs_.size()));
    for (std::size_t i = 0; i < steps[k].inputs.size(); ++i) {
      const int q = from[k][i];
      int entry = -1;
      if (q >= 0) {
        const auto& theirs = steps[static_cast<std::size_t>(q)].provides;
        for (std::size_t o = 0; o < theirs.size(); ++o) {
          if (theirs[o].def->index == steps[k].inputs[i].def->index) entry = entry_of[static_cast<std::size_t>(q)][o];
        }
      }
      layout->inputs_.push_back(entry);
    }
  }
  layout->size_ = round_up(std::max<std::size_t>(offset, 1), kBlockAlign);

  // The empty block: every header not measured, every value as its type constructs it (NaN).
  layout->blank_.reset(aligned_alloc_bytes(layout->size_));
  std::memset(layout->blank_.get(), 0, layout->size_);
  for (const Entry& e : layout->entries_) {
    for (int i = 0; i < e.count; ++i) {
      std::byte* p = layout->blank_.get() + e.offset + static_cast<std::size_t>(i) * e.stride;
      ::new (p) SlotHeader{};
      if (e.def->init != nullptr) {
        e.def->init(p + sizeof(SlotHeader));
      } else {
        init_from_fields(*e.def, p + sizeof(SlotHeader));
      }
    }
  }
  layout->make_field_table();
  return layout;
}

namespace {

struct Flattener {
  std::vector<FieldColumn>& out;
  FieldColumn base;  // output, instance, eye, analysis

  const FieldDef* list = nullptr;  // while flattening a list's items
  std::string field_path;          // the path of the field being flattened: its columns' paths start with it

  void add(const FieldDef& f, const std::string& path, ScalarType scalar, std::size_t at, int length = 1,
           std::ptrdiff_t count_offset = -1, int item = -1) {
    FieldColumn c = base;
    c.list = item >= 0 ? list : nullptr;
    c.field = &f;
    c.path = path;
    // The column's part of its field ("x", "center.y", "" for a one-column field): its unit and its sign.
    const std::string part = path.size() > field_path.size() ? path.substr(field_path.size() + 1) : std::string();
    c.units = f.units_of(part);
    c.signs = f.sign_of(part);
    c.scalar = scalar;
    c.offset = at;
    c.length = length;
    c.count_offset = count_offset;
    c.item = item;
    out.push_back(std::move(c));
  }

  void point(const FieldDef& f, const std::string& path, std::size_t at, std::ptrdiff_t count_offset, int item) {
    add(f, path + ".x", ScalarType::Float64, at + offsetof(Point, x), 1, count_offset, item);
    add(f, path + ".y", ScalarType::Float64, at + offsetof(Point, y), 1, count_offset, item);
  }

  /// One field at block offset `at`. Inside a list, `count_offset` is the list's count and `item`
  /// the item's place.
  void field(const FieldDef& f, const std::string& path, std::size_t at, std::ptrdiff_t count_offset = -1, int item = -1) {
    struct Restore {
      std::string& ref;
      std::string saved;
      ~Restore() { ref = std::move(saved); }
    } restore{field_path, field_path};
    field_path = path;
    switch (f.type) {
      case FieldType::Number: add(f, path, ScalarType::Float64, at, 1, count_offset, item); return;
      case FieldType::Label: add(f, path, ScalarType::Int32, at, 1, count_offset, item); return;
      case FieldType::Point: point(f, path, at, count_offset, item); return;
      case FieldType::Vector3:
        add(f, path + ".x", ScalarType::Float64, at + offsetof(Vec3, x), 1, count_offset, item);
        add(f, path + ".y", ScalarType::Float64, at + offsetof(Vec3, y), 1, count_offset, item);
        add(f, path + ".z", ScalarType::Float64, at + offsetof(Vec3, z), 1, count_offset, item);
        return;
      case FieldType::Quaternion:
        add(f, path + ".w", ScalarType::Float64, at + offsetof(Quaternion, w), 1, count_offset, item);
        add(f, path + ".x", ScalarType::Float64, at + offsetof(Quaternion, x), 1, count_offset, item);
        add(f, path + ".y", ScalarType::Float64, at + offsetof(Quaternion, y), 1, count_offset, item);
        add(f, path + ".z", ScalarType::Float64, at + offsetof(Quaternion, z), 1, count_offset, item);
        return;
      case FieldType::Euler:
        add(f, path + ".z", ScalarType::Float64, at + offsetof(Euler, z), 1, count_offset, item);
        add(f, path + ".y", ScalarType::Float64, at + offsetof(Euler, y), 1, count_offset, item);
        add(f, path + ".x", ScalarType::Float64, at + offsetof(Euler, x), 1, count_offset, item);
        return;
      case FieldType::Ellipse:
        point(f, path + ".center", at + offsetof(Ellipse, center), count_offset, item);
        add(f, path + ".major", ScalarType::Float64, at + offsetof(Ellipse, major), 1, count_offset, item);
        add(f, path + ".minor", ScalarType::Float64, at + offsetof(Ellipse, minor), 1, count_offset, item);
        add(f, path + ".angle", ScalarType::Float64, at + offsetof(Ellipse, angle), 1, count_offset, item);
        return;
      case FieldType::Radial: {
        const auto count = static_cast<std::ptrdiff_t>(at + f.count_offset);
        point(f, path + ".origin", at + offsetof(Radial<1>, origin), count_offset, item);
        add(f, path + ".count", ScalarType::Int32, at + f.count_offset, 1, count_offset, item);
        add(f, path + ".radii", ScalarType::Float32, at + f.data_offset, f.capacity, count, item);
        return;
      }
      case FieldType::Vector: {
        const auto count = static_cast<std::ptrdiff_t>(at + f.count_offset);
        add(f, path + ".count", ScalarType::Int32, at + f.count_offset, 1, count_offset, item);
        add(f, path + ".values", ScalarType::Float32, at + f.data_offset, f.capacity, count, item);
        return;
      }
      case FieldType::Polygon: {
        const auto count = static_cast<std::ptrdiff_t>(at + f.count_offset);
        add(f, path + ".count", ScalarType::Int32, at + f.count_offset, 1, count_offset, item);
        add(f, path + ".points", ScalarType::Float64, at + f.data_offset, 2 * f.capacity, count, item);
        return;
      }
      case FieldType::List: {
        const auto count = static_cast<std::ptrdiff_t>(at + f.count_offset);
        add(f, path + ".count", ScalarType::Int32, at + f.count_offset);
        list = &f;
        for (int j = 0; j < f.capacity; ++j) {
          const std::size_t item_at = at + f.data_offset + static_cast<std::size_t>(j) * f.item_size;
          for (const FieldDef& i : f.items) field(i, path + "[" + std::to_string(j) + "]." + i.id, item_at + i.offset, count, j);
        }
        list = nullptr;
        return;
      }
    }
  }
};

static_assert(offsetof(Radial<1>, origin) == offsetof(Radial<128>, origin), "a radial's origin comes first");

/// A value with no C++ type to construct it (a definition from a file): every number NaN, every
/// count 0, every label none, as the generated types start.
void init_from_fields(const OutputDef& def, std::byte* value) {
  std::memset(value, 0, def.size);
  std::vector<FieldColumn> columns;
  Flattener flat{columns, FieldColumn{}, nullptr};
  for (const FieldDef& f : def.fields) flat.field(f, f.id, f.offset);
  for (const FieldColumn& c : columns) {
    for (int i = 0; i < c.length; ++i) {
      std::byte* p = value + c.offset;
      switch (c.scalar) {
        case ScalarType::Float64: {
          const double nan = kNaN;
          std::memcpy(p + static_cast<std::size_t>(i) * sizeof(double), &nan, sizeof nan);
          break;
        }
        case ScalarType::Float32: {
          const float nan = std::numeric_limits<float>::quiet_NaN();
          std::memcpy(p + static_cast<std::size_t>(i) * sizeof(float), &nan, sizeof nan);
          break;
        }
        case ScalarType::Int32: {
          const bool count = c.path.size() >= 5 && c.path.compare(c.path.size() - 5, 5, "count") == 0;
          const std::int32_t v = count ? 0 : kNoLabel;
          std::memcpy(p + static_cast<std::size_t>(i) * sizeof v, &v, sizeof v);
          break;
        }
        case ScalarType::Status: break;
      }
    }
  }
}

FieldType field_type_named(const std::string& s) {
  for (int k = 0; k <= static_cast<int>(FieldType::List); ++k) {
    if (s == to_string(static_cast<FieldType>(k))) return static_cast<FieldType>(k);
  }
  throw std::invalid_argument("unknown field type \"" + s + "\"");
}

nlohmann::json field_json(const FieldDef& f) {
  nlohmann::json j = {{"id", f.id},         {"name", f.name},
                      {"units", f.units},   {"type", to_string(f.type)},
                      {"offset", f.offset}, {"capacity", f.capacity}};
  if (!f.part_units.empty()) j["part_units"] = f.part_units;
  if (!f.signs.empty()) j["signs"] = f.signs;
  if (!f.size_setting.empty()) {
    j["size_setting"] = f.size_setting;
    j["size_default"] = f.size_default;
  }
  if (f.short_vector) j["small"] = true;
  if (!f.by_light_setting.empty()) j["by_light"] = {{"setting", f.by_light_setting}, {"value", f.by_light_value}};
  if (f.count_offset != 0 || f.data_offset != 0) {
    j["count_offset"] = f.count_offset;
    j["data_offset"] = f.data_offset;
  }
  if (f.type == FieldType::List) {
    j["item_size"] = f.item_size;
    nlohmann::json items = nlohmann::json::array();
    for (const auto& i : f.items) items.push_back(field_json(i));
    j["items"] = items;
  }
  if (!f.values.empty()) j["values"] = f.values;
  return j;
}

FieldDef field_from_json(const nlohmann::json& j) {
  FieldDef f;
  f.id = j.at("id").get<std::string>();
  f.name = j.value("name", f.id);
  f.units = j.value("units", "");
  f.part_units = j.value("part_units", std::map<std::string, std::string>{});
  f.signs = j.value("signs", std::map<std::string, std::string>{});
  f.type = field_type_named(j.at("type").get<std::string>());
  f.offset = j.at("offset").get<std::size_t>();
  f.capacity = j.value("capacity", 1);
  f.size_setting = j.value("size_setting", "");
  f.size_default = j.value("size_default", 0);
  f.short_vector = j.value("small", false);
  if (const auto it = j.find("by_light"); it != j.end()) {
    f.by_light_setting = it->value("setting", "");
    f.by_light_value = it->value("value", "");
  }
  f.count_offset = j.value("count_offset", std::size_t{0});
  f.data_offset = j.value("data_offset", std::size_t{0});
  f.item_size = j.value("item_size", std::size_t{0});
  for (const auto& i : j.value("items", nlohmann::json::array())) f.items.push_back(field_from_json(i));
  f.values = j.value("values", std::vector<std::string>{});
  return f;
}

std::string hex_hash(std::uint64_t v) {
  char buf[17];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
  return buf;
}

}  // namespace

nlohmann::json output_def_json(const OutputDef& def) {
  nlohmann::json fields = nlohmann::json::array();
  for (const auto& f : def.fields) fields.push_back(field_json(f));
  return {{"id", def.id},
          {"name", def.name},
          {"scope", to_string(def.scope)},
          {"hash", hex_hash(def.hash)},
          {"size", def.size},
          {"align", def.align},
          {"quality", def.quality},
          {"fields", fields},
          {"definition", def.json}};
}

OutputDef output_def_from_json(const nlohmann::json& j) {
  if (!j.is_object() || !j.contains("id") || !j.contains("fields") || !j.contains("size")) {
    throw std::invalid_argument("not an output definition");
  }
  OutputDef d;
  d.id = j.at("id").get<std::string>();
  d.name = j.value("name", d.id);
  const std::string scope = j.value("scope", "view");
  d.scope = scope == "eye" ? Scope::Eye : scope == "frame" ? Scope::Frame : Scope::View;
  d.hash = std::stoull(j.value("hash", std::string("0")), nullptr, 16);
  d.size = j.at("size").get<std::size_t>();
  d.align = j.value("align", std::size_t{8});
  if (d.size == 0 || d.align == 0 || d.align > 8) throw std::invalid_argument(d.id + ": a size and an alignment of at most 8");
  d.quality = j.value("quality", "");
  for (const auto& f : j.at("fields")) d.fields.push_back(field_from_json(f));
  d.json = j.value("definition", "");
  return d;
}

Mark mark_of(const OutputDef& def) {
  const nlohmann::json file = nlohmann::json::parse(def.json, nullptr, false);
  return file.is_object() && file.value("status", "") == "stable" ? Mark::Stable : Mark::Changing;
}

const std::string& ModelOut::id() const {
  static const std::string kNone;
  return def_ != nullptr ? def_->id : kNone;
}

const SampleLayout::Entry* SampleLayout::entry_read_by(int producer, const OutputDef* def) const {
  if (def == nullptr || producer < 0 || producer >= static_cast<int>(input_base_.size())) return nullptr;
  const int first = input_base_[static_cast<std::size_t>(producer)];
  const int end = producer + 1 < static_cast<int>(input_base_.size()) ? input_base_[static_cast<std::size_t>(producer) + 1]
                                                                      : static_cast<int>(inputs_.size());
  for (int i = first; i < end; ++i) {
    const int e = inputs_[static_cast<std::size_t>(i)];
    if (e >= 0 && entries_[static_cast<std::size_t>(e)].def->index == def->index) return &entries_[static_cast<std::size_t>(e)];
  }
  return nullptr;
}

int SampleLayout::producers_of(const OutputDef* def) const {
  int n = 0;
  for (const Entry& e : entries_) n += def != nullptr && e.def->index == def->index ? 1 : 0;
  return n;
}

void SampleLayout::make_field_table() {
  field_table_.clear();
  for (const Entry& e : entries_) {
    for (int i = 0; i < e.count; ++i) {
      const std::size_t at = e.offset + static_cast<std::size_t>(i) * e.stride;
      FieldColumn base;
      base.output = e.def;
      base.producer = e.producer;
      base.instance = i;
      base.eye = e.def->scope == Scope::View ? index(view_eye(i)) : e.def->scope == Scope::Eye ? i : -1;
      base.analysis = e.analysis;
      base.ahead = e.ahead;
      auto header = [&](const char* path, ScalarType scalar, std::size_t off) {
        FieldColumn c = base;
        c.path = path;
        c.scalar = scalar;
        c.offset = at + off;
        field_table_.push_back(std::move(c));
      };
      header("status", ScalarType::Status, offsetof(SlotHeader, status));
      header("quality", ScalarType::Float32, offsetof(SlotHeader, quality));
      Flattener flat{field_table_, base, nullptr};
      for (const FieldDef& f : e.def->fields) flat.field(f, f.id, at + sizeof(SlotHeader) + f.offset);
    }
  }
}

// ---- Blocks ----

std::byte* SampleBlock::slot(int index, int producer, int output, int instance) {
  const SampleLayout::Entry* e = layout_->output_entry(producer, output);
  if (!e || e->def->index != index) {
    const OutputDef* d = OutputCatalog::instance().at(index);
    const std::string id = d ? d->id : "output " + std::to_string(index);
    if (!e && layout_->entry(index) == nullptr) throw std::logic_error("this profile's samples have no " + id);
    throw std::logic_error(id + ": this handle isn't one this layout gave its producer");
  }
  if (instance < 0 || instance >= e->count) {
    throw std::logic_error(e->def->id + " has no instance " + std::to_string(instance));
  }
  return data_ + e->offset + static_cast<std::size_t>(instance) * e->stride;
}

std::unique_ptr<SampleBlock> SampleBlock::make(SampleLayoutPtr layout) {
  if (!layout) throw std::invalid_argument("SampleBlock::make: no layout");
  auto b = std::make_unique<SampleBlock>();
  b->own_.reset(aligned_alloc_bytes(layout->size()));
  b->data_ = b->own_.get();
  b->layout_ = std::move(layout);
  b->clear();
  return b;
}

std::unique_ptr<SampleBlock> SampleBlock::copy_of(const SampleBlock& other) {
  auto b = make(other.layout_);
  // What the steps that read ahead had added before the copy (PLUGINS-SPEC 23.3): the copy shows
  // those, not what they may be writing while it's made.
  const std::uint64_t done = other.ahead_done();
  std::memcpy(b->data_, other.data_, other.layout_->size());
  b->info = other.info;
  b->ahead_done_.store(done, std::memory_order_relaxed);
  return b;
}

void SampleBlock::clear() {
  std::memcpy(data_, layout_->blank(), layout_->size());
  info = {};
  ahead_done_.store(0, std::memory_order_relaxed);
}

SampleRef& SampleRef::operator=(const SampleRef& other) {
  if (this != &other) {
    other.retain();
    release();
    block_ = other.block_;
  }
  return *this;
}

SampleRef& SampleRef::operator=(SampleRef&& other) noexcept {
  if (this != &other) {
    release();
    block_ = other.block_;
    other.block_ = nullptr;
  }
  return *this;
}

void SampleRef::release() {
  if (block_ && block_->refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    if (block_->pool_) block_->pool_->give_back(block_);
    else delete block_;  // a standalone block, adopted
  }
}

SamplePool::SamplePool(SampleLayoutPtr layout, std::size_t count) : layout_(std::move(layout)) {
  if (!layout_ || count == 0) throw std::invalid_argument("SamplePool: a layout and at least one block");
  stride_ = layout_->size();
  memory_ = aligned_alloc_bytes(stride_ * count);
  blocks_.reserve(count);
  free_.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    auto b = std::make_unique<SampleBlock>();
    b->layout_ = layout_;
    b->data_ = memory_ + i * stride_;
    b->pool_ = this;
    b->clear();
    free_.push_back(b.get());
    blocks_.push_back(std::move(b));
  }
}

SamplePool::~SamplePool() {
  // Every block must be back: a SampleRef outliving its pool would point to freed memory.
  assert(available() == capacity() && "SamplePool destroyed while samples are still in use");
  aligned_free_bytes(memory_);
}

SampleRef SamplePool::acquire() {
  SampleBlock* b = nullptr;
  {
    std::lock_guard lock(mutex_);
    if (free_.empty()) return {};
    b = free_.back();
    free_.pop_back();
  }
  b->clear();
  return SampleRef(b);
}

std::size_t SamplePool::available() const {
  std::lock_guard lock(mutex_);
  return free_.size();
}

void SamplePool::give_back(SampleBlock* block) {
  std::lock_guard lock(mutex_);
  free_.push_back(block);
}

// ---- Reading by field table ----

void write_number(SampleBlock& block, const FieldColumn& c, int i, double value) {
  if (i < 0 || i >= c.length) return;
  std::byte* data = block.data_;
  switch (c.scalar) {
    case ScalarType::Float64:
      std::memcpy(data + c.offset + static_cast<std::size_t>(i) * sizeof value, &value, sizeof value);
      return;
    case ScalarType::Float32: {
      const auto f = static_cast<float>(value);
      std::memcpy(data + c.offset + static_cast<std::size_t>(i) * sizeof f, &f, sizeof f);
      return;
    }
    case ScalarType::Int32: {
      const std::int32_t v = std::isnan(value) ? 0 : static_cast<std::int32_t>(value);
      std::memcpy(data + c.offset + static_cast<std::size_t>(i) * sizeof v, &v, sizeof v);
      return;
    }
    case ScalarType::Status: data[c.offset] = static_cast<std::byte>(std::isnan(value) ? 0 : static_cast<int>(value)); return;
  }
}

double read_number(const SampleBlock& block, const FieldColumn& c, int i) {
  if (i < 0 || i >= c.length) return kNaN;
  // A step that reads ahead adds its outputs later (PLUGINS-SPEC 23.3): until then, not there.
  if (c.ahead >= 0 && !block.ahead_there(c.ahead)) return kNaN;
  const std::byte* data = block.data();
  if (c.count_offset >= 0) {
    std::int32_t count = 0;
    std::memcpy(&count, data + c.count_offset, sizeof count);
    if (c.item >= 0) {
      if (c.item >= count) return kNaN;  // an unused list item
    } else if (c.field && c.field->capacity > 0) {
      const int per = c.length / c.field->capacity;  // 2 for a polygon's points (x, y)
      if (i >= count * per) return kNaN;
    }
  }
  switch (c.scalar) {
    case ScalarType::Float64: {
      double v;
      std::memcpy(&v, data + c.offset + static_cast<std::size_t>(i) * sizeof v, sizeof v);
      return v;
    }
    case ScalarType::Float32: {
      float v;
      std::memcpy(&v, data + c.offset + static_cast<std::size_t>(i) * sizeof v, sizeof v);
      return v;
    }
    case ScalarType::Int32: {
      std::int32_t v;
      std::memcpy(&v, data + c.offset + static_cast<std::size_t>(i) * sizeof v, sizeof v);
      return v;
    }
    case ScalarType::Status: return static_cast<double>(static_cast<std::uint8_t>(data[c.offset]));
  }
  return kNaN;
}

static_assert(offsetof(Ellipse, center) == 0, "read_point reads an ellipse's center as a point");

namespace {
std::optional<Point> read_point_at(const SampleBlock& block, std::string_view id, Eye eye, int view) {
  const OutputDef* def = OutputCatalog::instance().find(id);
  if (!def) return std::nullopt;
  const SampleLayout& layout = block.layout();
  const SampleLayout::Entry* e = layout.entry(def->index);
  if (!e) return std::nullopt;
  const int instance = def->scope == Scope::View ? view : def->scope == Scope::Eye ? index(eye) : 0;
  if (instance < 0 || instance >= e->count) return std::nullopt;
  if (!block.ahead_there(e->ahead)) return std::nullopt;  // a step that reads ahead hasn't added it yet
  const std::byte* p = block.data() + e->offset + static_cast<std::size_t>(instance) * e->stride;
  SlotHeader h;
  std::memcpy(&h, p, sizeof h);
  if (h.status != Status::Good) return std::nullopt;
  for (const FieldDef& f : def->fields) {
    if (f.type == FieldType::List) {
      // A list's first item's point (the glints': the first glint, P1), if the list has one.
      const std::byte* list = p + sizeof(SlotHeader) + f.offset;
      std::int32_t count = 0;
      std::memcpy(&count, list + f.count_offset, sizeof count);
      if (count < 1) continue;
      for (const FieldDef& item : f.items) {
        if (item.type != FieldType::Point) continue;
        Point point;
        std::memcpy(&point, list + f.data_offset + item.offset, sizeof point);
        return point;
      }
      continue;
    }
    if (f.type != FieldType::Point && f.type != FieldType::Ellipse) continue;
    Point point;  // an ellipse starts with its center
    std::memcpy(&point, p + sizeof(SlotHeader) + f.offset, sizeof point);
    return point;
  }
  return std::nullopt;
}
}  // namespace

std::optional<Point> read_point(const SampleBlock& block, std::string_view id, Eye eye) {
  return read_point_at(block, id, eye, block.layout().view_of(eye));
}

std::optional<Point> read_point_of_view(const SampleBlock& block, std::string_view id, int view) {
  const SampleLayout& layout = block.layout();
  if (view < 0 || view >= layout.view_count()) return std::nullopt;
  return read_point_at(block, id, layout.view_eye(view), view);
}

std::optional<OutputValue> read_output_of_view(const SampleBlock& block, std::string_view id, int view, bool measured_only) {
  const SampleLayout& layout = block.layout();
  const OutputDef* def = OutputCatalog::instance().find(id);
  if (!def) return std::nullopt;
  // A frame's output has one instance; a view's or an eye's needs the view.
  if (def->scope != Scope::Frame && (view < 0 || view >= layout.view_count())) return std::nullopt;
  const SampleLayout::Entry* e = layout.entry(def->index);
  if (!e) return std::nullopt;
  const int instance = def->scope == Scope::View ? view : def->scope == Scope::Eye ? index(layout.view_eye(view)) : 0;
  if (instance < 0 || instance >= e->count) return std::nullopt;
  if (!block.ahead_there(e->ahead)) return std::nullopt;  // a step that reads ahead hasn't added it yet
  const std::byte* p = block.data() + e->offset + static_cast<std::size_t>(instance) * e->stride;
  SlotHeader h;
  std::memcpy(&h, p, sizeof h);
  if (measured_only && h.status != Status::Good) return std::nullopt;
  return OutputValue{def, p + sizeof(SlotHeader), h.status};
}

const FieldDef* find_field(const OutputDef& def, std::string_view path, const FieldDef** list) {
  if (list) *list = nullptr;
  const auto dot = path.find('.');
  const std::string_view head = path.substr(0, dot);
  for (const FieldDef& f : def.fields) {
    if (f.id != head) continue;
    if (dot == std::string_view::npos) return &f;
    if (f.type != FieldType::List) return nullptr;
    const std::string_view rest = path.substr(dot + 1);
    for (const FieldDef& item : f.items) {
      if (item.id == rest) {
        if (list) *list = &f;
        return &item;
      }
    }
    return nullptr;
  }
  return nullptr;
}

const char* to_string(OverlayMark::Kind kind) {
  switch (kind) {
    case OverlayMark::Kind::Spot: return "spot";
    case OverlayMark::Kind::Cross: return "cross";
    case OverlayMark::Kind::Contour: return "contour";
    case OverlayMark::Kind::Ellipse: return "ellipse";
    case OverlayMark::Kind::Outline: return "outline";
    case OverlayMark::Kind::Square: return "square";
    case OverlayMark::Kind::Eye: return "eye";
    case OverlayMark::Kind::Lights: return "lights";
    case OverlayMark::Kind::Shape: return "shape";
  }
  return "spot";
}

nlohmann::json to_json(const OverlayMark& m) {
  char color[16];
  std::snprintf(color, sizeof color, "#%08X", static_cast<unsigned>(m.color));
  nlohmann::json j = {{"mark", to_string(m.kind)}, {"output", m.output}, {"field", m.field}, {"color", color}};
  if (!m.size.empty()) j["size"] = m.size;
  if (!m.label.empty()) j["label"] = m.label;
  if (!m.angle.empty()) j["angle"] = m.angle;
  if (!m.cosines.empty()) j["cosines"] = m.cosines;
  if (!m.sines.empty()) j["sines"] = m.sines;
  if (!m.value.empty()) j["value"] = m.value;
  if (!m.camera.empty()) j["camera"] = m.camera;
  if (!m.missing.empty()) j["missing"] = m.missing;
  if (!m.model.empty()) j["model"] = m.model;
  if (!m.follow.empty()) j["follow"] = m.follow;
  if (m.step > 0) j["step"] = m.step;
  if (!m.radius.empty()) j["radius"] = m.radius;
  if (!m.mode.empty()) j["mode"] = m.mode;
  if (!m.layer.empty()) j["layer"] = m.layer;
  return j;
}

}  // namespace oi
