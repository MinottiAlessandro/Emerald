#pragma once

#include <QPointF>
#include <QVector>

namespace GraphLayoutTree {

struct Quad {
  QPointF center;
  QPointF massCenter;
  qreal half = 0.0;
  qreal mass = 0.0;
  int body = -1;
  int children[4] = {-1, -1, -1, -1};

  bool isLeaf() const {
    // Children are allocated lazily in any quadrant.
    return children[0] < 0 && children[1] < 0 && children[2] < 0 && children[3] < 0;
  }
};

inline int quadrant(const Quad &quad, const QPointF &point) {
  return (point.x() >= quad.center.x() ? 1 : 0) |
         (point.y() >= quad.center.y() ? 2 : 0);
}

inline int addChild(QVector<Quad> &tree, int parent, int which) {
  const Quad parentCopy = tree.at(parent);
  const qreal half = parentCopy.half * 0.5;
  const QPointF offset((which & 1) ? half : -half, (which & 2) ? half : -half);
  const int child = tree.size();
  tree.push_back({parentCopy.center + offset, {}, half});
  tree[parent].children[which] = child;
  return child;
}

inline void insertBody(QVector<Quad> &tree, int quadIndex, int body,
                       const QVector<QPointF> &positions, int depth = 0) {
  const QPointF point = positions.at(body);
  Quad &quad = tree[quadIndex];
  const qreal oldMass = quad.mass;
  quad.mass += 1.0;
  quad.massCenter =
      oldMass <= 0.0 ? point : (quad.massCenter * oldMass + point) / quad.mass;

  const bool leaf = quad.isLeaf();
  if (leaf && quad.body < 0) {
    quad.body = body;
    return;
  }
  if (depth >= 18)
    return; // effectively coincident bodies are represented by aggregate mass

  if (leaf) {
    const int previous = quad.body;
    quad.body = -1;
    const int oldQuadrant = quadrant(quad, positions.at(previous));
    int child = addChild(tree, quadIndex, oldQuadrant);
    insertBody(tree, child, previous, positions, depth + 1);
  }

  const int which = quadrant(tree.at(quadIndex), point);
  int child = tree.at(quadIndex).children[which];
  if (child < 0)
    child = addChild(tree, quadIndex, which);
  insertBody(tree, child, body, positions, depth + 1);
}

} // namespace GraphLayoutTree
