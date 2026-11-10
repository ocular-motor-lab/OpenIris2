#include "openiris/output_store.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "openiris/settings.hpp"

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
    case FieldType::Profile: return "profile";
    case FieldType::Vector: return "vector";
    case FieldType::Polygon: return "polygon";
    case FieldType::List: return "list";
  }
  return "number";
}

// ---- Catalog ----

const OutputCatalog& OutputCatalog::instance() {
  static const OutputCatalog catalog;
  return catalog;
}

const OutputDef* OutputCatalog::find(std::string_view id) const {
  static const std::unordered_map<std::string_view, const OutputDef*> by_id = [] {
    std::unordered_map<std::string_view, const OutputDef*> m;
    for (const OutputDef* d : generated_outputs()) m.emplace(d->id, d);
    return m;
  }();
  const auto it = by_id.find(id);
  return it == by_id.end() ? nullptr : it->second;
}

// ---- Declarations ----

Declarations::Declarations(Settings& settings, std::string prefix, std::string plugin, int producer, bool analysis)
    : settings_(settings), prefix_(std::move(prefix)), producer_(producer) {
  declaration_.plugin = std::move(plugin);
  declaration_.prefix = prefix_;
  declaration_.analysis = analysis;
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

std::shared_ptr<const SampleLayout> SampleLayout::build(const std::vector<PluginDeclaration>& plugins,
                                                         std::vector<Eye> view_eyes) {
  const auto& catalog = OutputCatalog::instance().all();
  std::vector<std::string> problems;
  std::vector<int> producer_of(catalog.size(), -1);

  std::shared_ptr<SampleLayout> layout(new SampleLayout());
  layout->view_eyes_ = std::move(view_eyes);
  layout->by_index_.assign(catalog.size(), -1);

  // Who provides what: one producer per output (PLUGINS-SPEC 3.4).
  for (std::size_t k = 0; k < plugins.size(); ++k) {
    const PluginDeclaration& p = plugins[k];
    layout->producers_.push_back(p.plugin);
    layout->prefixes_.push_back(p.prefix);
    for (const auto& o : p.provides) {
      int& by = producer_of[static_cast<std::size_t>(o.def->index)];
      if (by == static_cast<int>(k)) {
        problems.push_back(p.plugin + " provides " + o.def->id + " twice");
      } else if (by >= 0) {
        problems.push_back(o.def->id + " is provided by both " + plugins[static_cast<std::size_t>(by)].plugin + " and " +
                           p.plugin + ": a profile can have only one");
      } else {
        by = static_cast<int>(k);
      }
    }
  }
  // Every input produced earlier in the frame (PLUGINS-SPEC 2, 5): no loops.
  for (std::size_t k = 0; k < plugins.size(); ++k) {
    const PluginDeclaration& p = plugins[k];
    for (const auto& in : p.inputs) {
      const int by = producer_of[static_cast<std::size_t>(in.def->index)];
      const char* verb = in.required ? " needs " : " can use ";
      if (by < 0) {
        if (in.required) problems.push_back(p.plugin + verb + in.def->id + ": no plugin in the profile provides it");
      } else if (by == static_cast<int>(k)) {
        problems.push_back(p.plugin + " reads " + in.def->id + ", which it provides itself");
      } else if (by > static_cast<int>(k)) {
        problems.push_back(p.plugin + verb + in.def->id + ", but " + plugins[static_cast<std::size_t>(by)].plugin +
                           ", which provides it, runs after it");
      }
    }
  }
  if (!problems.empty()) throw LayoutError(std::move(problems));

  // Slots in the order plugins run, then the order each declared its outputs. Each instance: a
  // 16-byte header, then the value (alignment 8 at most), rounded to 16.
  std::size_t offset = 0;
  for (std::size_t k = 0; k < plugins.size(); ++k) {
    for (const auto& o : plugins[k].provides) {
      if (o.def->align > alignof(SlotHeader)) throw std::logic_error(o.def->id + ": alignment above 8 isn't supported");
      Entry e;
      e.def = o.def;
      e.producer = static_cast<int>(k);
      e.analysis = plugins[k].analysis;
      e.count = layout->instances(o.def->scope);
      e.stride = round_up(sizeof(SlotHeader) + o.def->size, 16);
      e.offset = offset;
      offset += e.stride * static_cast<std::size_t>(e.count);
      layout->by_index_[static_cast<std::size_t>(o.def->index)] = static_cast<int>(layout->entries_.size());
      layout->entries_.push_back(e);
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
      e.def->init(p + sizeof(SlotHeader));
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

  void add(const FieldDef& f, const std::string& path, ScalarType scalar, std::size_t at, int length = 1,
           std::ptrdiff_t count_offset = -1, int item = -1) {
    FieldColumn c = base;
    c.list = item >= 0 ? list : nullptr;
    c.field = &f;
    c.path = path;
    c.units = f.units;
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
      case FieldType::Profile: {
        const auto count = static_cast<std::ptrdiff_t>(at + f.count_offset);
        add(f, path + ".count", ScalarType::Int32, at + f.count_offset, 1, count_offset, item);
        add(f, path + ".heights", ScalarType::Float32, at + f.data_offset, f.capacity, count, item);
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

}  // namespace

void SampleLayout::make_field_table() {
  field_table_.clear();
  for (const Entry& e : entries_) {
    for (int i = 0; i < e.count; ++i) {
      const std::size_t at = e.offset + static_cast<std::size_t>(i) * e.stride;
      FieldColumn base;
      base.output = e.def;
      base.instance = i;
      base.eye = e.def->scope == Scope::View ? index(view_eye(i)) : e.def->scope == Scope::Eye ? i : -1;
      base.analysis = e.analysis;
      auto header = [&](const char* path, ScalarType scalar, std::size_t off) {
        FieldColumn c = base;
        c.path = path;
        c.scalar = scalar;
        c.offset = at + off;
        field_table_.push_back(std::move(c));
      };
      header("status", ScalarType::Status, offsetof(SlotHeader, status));
      header("held", ScalarType::Bool, offsetof(SlotHeader, held));
      header("quality", ScalarType::Float32, offsetof(SlotHeader, quality));
      Flattener flat{field_table_, base, nullptr};
      for (const FieldDef& f : e.def->fields) flat.field(f, f.id, at + sizeof(SlotHeader) + f.offset);
    }
  }
}

// ---- Blocks ----

std::byte* SampleBlock::slot(int index, int producer, int instance) {
  const SampleLayout::Entry* e = layout_->entry(index);
  if (!e) {
    throw std::logic_error("this profile's samples have no " + generated_outputs().at(static_cast<std::size_t>(index))->id);
  }
  if (e->producer != producer) {
    throw std::logic_error(e->def->id + " is provided by " + layout_->producers().at(static_cast<std::size_t>(e->producer)) +
                           ": another plugin can't write it");
  }
  if (instance < 0 || instance >= e->count) {
    throw std::logic_error(e->def->id + " has no instance " + std::to_string(instance));
  }
  return data_ + e->offset + static_cast<std::size_t>(instance) * e->stride;
}

void SampleBlock::hold_slot(int index, int producer, int instance, const SampleBlock& earlier) {
  if (earlier.layout_ != layout_) throw std::logic_error("hold: the earlier sample has another layout");
  std::byte* p = slot(index, producer, instance);
  const std::size_t offset = static_cast<std::size_t>(p - data_);
  std::memcpy(p, earlier.data_ + offset, layout_->entry(index)->stride);
  std::launder(reinterpret_cast<SlotHeader*>(p))->held = true;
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
  std::memcpy(b->data_, other.data_, other.layout_->size());
  b->info = other.info;
  return b;
}

void SampleBlock::clear() {
  std::memcpy(data_, layout_->blank(), layout_->size());
  info = {};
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
    case ScalarType::Bool: data[c.offset] = static_cast<std::byte>(!std::isnan(value) && value != 0 ? 1 : 0); return;
  }
}

const OutputDef* find_output_def(const std::string& id) {
  for (const OutputDef* d : generated_outputs()) {
    if (d->id == id) return d;
  }
  return nullptr;
}

double read_number(const SampleBlock& block, const FieldColumn& c, int i) {
  if (i < 0 || i >= c.length) return kNaN;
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
    case ScalarType::Bool: return data[c.offset] != std::byte{0} ? 1.0 : 0.0;
  }
  return kNaN;
}

static_assert(offsetof(Ellipse, center) == 0, "read_point reads an ellipse's center as a point");

std::optional<Point> read_point(const SampleBlock& block, std::string_view id, Eye eye) {
  const OutputDef* def = OutputCatalog::instance().find(id);
  if (!def) return std::nullopt;
  const SampleLayout& layout = block.layout();
  const SampleLayout::Entry* e = layout.entry(def->index);
  if (!e) return std::nullopt;
  const int instance = def->scope == Scope::View ? layout.view_of(eye) : def->scope == Scope::Eye ? index(eye) : 0;
  if (instance < 0 || instance >= e->count) return std::nullopt;
  const std::byte* p = block.data() + e->offset + static_cast<std::size_t>(instance) * e->stride;
  SlotHeader h;
  std::memcpy(&h, p, sizeof h);
  if (h.status != Status::Good) return std::nullopt;
  for (const FieldDef& f : def->fields) {
    if (f.type != FieldType::Point && f.type != FieldType::Ellipse) continue;
    Point point;  // an ellipse starts with its center
    std::memcpy(&point, p + sizeof(SlotHeader) + f.offset, sizeof point);
    return point;
  }
  return std::nullopt;
}

}  // namespace oi
