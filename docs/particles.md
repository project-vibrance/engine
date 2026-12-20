# 2D particles

Link an application against `vibrance::engine`. `ParticleSystem2D` owns the
simulation and can run without a window. A particle layer draws a system in
an existing `Renderer2DScene`. Several layers can draw the same system with
different sprites, shapes or stacking orders.

```cpp
#include <vibranceUI/renderer/common/particle_layer2d.h>

vibrance::ParticleSystem2D particles({ .capacity = 128, .seed = 42 });
vibrance::ParticleEmitter2D sparks;
sparks.region = { vibrance::ParticleSpawnShape2D::eDisc, { 120, 80 }, { 8, 8 } };
sparks.velocity = { { -90, -110 }, { 90, -45 } };
sparks.acceleration = { 0, 120 };
sparks.lifetime = { .3f, .9f };
sparks.diameter = { 2, 5 };
sparks.startColour = { 1, .8f, .4f, 1 };
sparks.endColour = { 1, .3f, .1f, 0 };
sparks.endSizeScale = .4f;
const auto emitter = particles.add_emitter(sparks);
const auto layer = vibrance::create_particle_layer_2d(scene, { .parent = panel, .layer = -3 });

particles.burst(emitter, 24);

const auto update = [&](double elapsedSeconds) {
    particles.advance(elapsedSeconds);
    vibrance::sync_particle_layer_2d(scene, layer, particles);
};
```

## Simulation

- A system has a shared capacity. Continuous emission uses `particlesPerSecond`
  and stops when `emitting` is false. `burst()` returns the number emitted and
  accepts an optional region for that burst. A full pool drops excess emissions.
- Spawn regions sample a point, box or ellipse. Emitters sample velocity,
  lifetime, diameter, rotation, angular velocity and depth. Each particle
  interpolates its size and colour over its lifetime.
- Use `configure_emitter()` to change future births or `remove_emitter()` to stop
  an emitter. Existing particles retain their sampled settings and finish
  their lifetimes. `reset()` clears particles and restores the original random
  seed and emission clocks while keeping the emitters.
- Pass elapsed seconds to `advance()`. The system uses a fixed step and limits
  catch-up work to `maximumSubsteps`. Pause the system with `set_paused(true)`.
  Explicit bursts can still populate a paused system.
- Fields can apply a uniform acceleration, or act around a point or swept
  segment with distance falloff. A positive `radialStrength` pushes away and
  a negative value pulls in. Use `apply_impulse()` for an immediate velocity
  change, such as a swept cursor gust. `depthResponse` controls how strongly
  the field affects far and near particles.
- Bounds can kill, wrap or reflect particles on either axis. A caller can
  rescale existing positions with `transform_positions()` when its viewport
  changes.

## Drawing

Particle layers use the normal 2D shape and sprite paths. Supply a
`Media2DHandle` in `ParticleLayerOptions2D::sprite` for textured particles.
Set `emitter` to draw only one emitter or leave it at zero to draw them all.
Use the layer's `parent` to inherit clipping from an existing panel and pass
a parallax vector to `sync_particle_layer_2d()` to shift each particle by its
depth.

The layer grows its draw pool as needed and reuses slots as particles expire.
It skips unchanged draw state and invalidates the particle layer once per
changed update. Its shapes accept no input. Use `destroy_particle_layer_2d()`
to release the draw pool, or recreate the layer after clearing its scene.
