# Nine-slice UI panels

Include `engine/nine_slice.hpp` in an adapter. The C++20 header has no game or GPU dependencies. Use `engine::ui::NineSlice<Texture>` with a texture ID, image pointer or another resource handle.

```cpp
engine::ui::NineSlice<unsigned> box;
box.borders = {8, 6, 8, 6};
if (!box.atlas(textureId, {0, 0, 96, 64}, {16, 12, 16, 12})) return;
box.horizontal = box.vertical = engine::ui::Fill::tile;
box.center = engine::ui::Fill::stretch;
box.pieces[1].repeatWidth = box.pieces[7].repeatWidth = 32;
box.pieces[3].repeatHeight = box.pieces[5].repeatHeight = 20;
bool drawn = box.draw({10, 10, 213, 95}, emit, {scaleX, scaleY, offsetX, offsetY});
```

- Supply a callable `emit(texture, destinationRect, sourceRect)` that submits one textured quad. Rectangles use left, top, right and bottom coordinates with exclusive right and bottom edges. Source rectangles use pixels. Destination rectangles use logical units followed by the optional scale and translation.
- For separate textures, assign each of the nine `pieces` in row-major order. Each piece contains a texture handle, a source rectangle and optional logical repeat sizes. The default repeat size is the source size. Only the last partial tile on each axis crops the source.
- The four destination borders shrink proportionally if necessary. A collapsed cell emits nothing. Skip the centre with `drawCenter=false`. For hollow trim, supply a span of backing rectangles in logical coordinates as the fourth draw argument. Each replaces part of the centre and samples the centre texture independently.
- The draw order is trim followed by backing, for front-to-back submission. Reverse the resulting list in a painter's-order renderer. The final argument limits the quad count, defaulting to 8192. Invalid layout or budget overflow returns false before emitting any quads. The sink owns texture validation and lifetime.

## Champions integration

Use `champions::display::Interface::Panel` and `Interface::panel(style, bounds, layer)` for custom RGBA images. The interface retains image references, validates atlas bounds and rolls back rejected submissions. The transform maps into the same centred coordinates used by other widgets.

Ground item tooltips use the same engine layout with a guest sprite callback. The Return to Arms adapter selects disc textures, sets the corner dimensions and supplies five strips underneath the transparent trim. Its fallback is the original inventory panel.

Run the CMake target `engine_nine_slice_test` and its executable for the standalone geometry tests. The two regional `rta_armor.py` probes cover the adapter and RGBA path.
