#include "core/annotation.h"

#include <utility>

namespace cw::core {

void AnnotationDocument::push_history() {
  history_.push_back(strokes_);
  if (history_.size() > kMaxUndoDepth) {
    history_.erase(history_.begin());
  }
}

void AnnotationDocument::add_stroke(Stroke stroke) {
  if (stroke.points.empty()) {
    return;
  }
  push_history();
  strokes_.push_back(std::move(stroke));
}

void AnnotationDocument::clear() {
  if (strokes_.empty()) {
    return;
  }
  push_history();
  strokes_.clear();
}

bool AnnotationDocument::undo() {
  if (history_.empty()) {
    return false;
  }
  strokes_ = std::move(history_.back());
  history_.pop_back();
  return true;
}

}  // namespace cw::core
