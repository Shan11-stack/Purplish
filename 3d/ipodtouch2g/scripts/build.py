# Builds ipodtouch2g.blend + ipodtouch2g.usdz from scratch (no source model): iPod touch 2nd gen, A1288.
# Run: blender -b --factory-startup --python build.py
# Dimensions: Apple dimensional drawing for the 2nd gen (reference only, not shipped), see NOTES.md.
# App conventions (same as iphone2g / iphone3g / iphone3gs): Z-up, screen faces -Y, 1 unit = 23.70 mm, body centre at
# the origin, node names display / screen_glass / home_button / lock_button / volume_up / volume_down, display UV 0..1
# (u along +X, v along +Z), each part's origin at its own centre, exported triangulated.
# All geometry below is written in mm (x right seen from the front, z up, "depth" = mm behind the front plane) and
# scaled to app units at the end.
import bpy, bmesh, math, os, re
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
from mathutils.geometry import tessellate_polygon
from mathutils.interpolate import poly_3d_calc

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "ipodtouch2g"
MM_PER_UNIT = 23.70

# ---- dimensions (mm) -------------------------------------------------------------------------------------------
W, H, D = 61.9, 111.0, 8.5            # body
a, b = W / 2, H / 2
R = 9.5                               # outline corner radius (estimate, 9-10)
YW = 2.0                              # depth of the widest line (front edge flares out to it, back rolls in from it)
LIP_D, LIP_W = 1.2, 1.0               # bezel: flare inset seen from the front, flat front lip width
GLASS_D = LIP_D + LIP_W               # glass edge inset from the outline (2.2)
GLASS_Y = 0.10                        # depth of the front glass plane (black glass, screen_glass, Home button rim)
GLASS_T = 1.0                         # glass thickness (as iphone3g / iphone3gs)
DISP_Y = GLASS_Y + GLASS_T + 0.05     # display, 1.05 behind the glass front (as iphone3g / iphone3gs)
PIT_Y = DISP_Y + 0.02                 # matt black floor round (and under) the display: lcd_surround
CAP_Y = 0.9                           # hidden floor under the glass (the LCD well goes deeper)
# back shape: depth = YW + E(inset) * (DOME_A + DOME_C * (1-|x/a|^NX) * (1-|z/b|^NZ)), E = edge roll over R mm
ROLL_P, DOME_A, DOME_C, NX, NZ = 3.0, 4.0, 2.5, 2.9, 3.5
END_K, END_L = 0.36, 12.0               # top and bottom ends roll softer: depth eased over the last END_L mm (cubic:
                                        # curvature stays continuous, no kink line across the mirror back)
SCREEN_W, SCREEN_H = 49.9, 74.9       # active display, centred
LCD_BORDER = 0.35                     # black border between the display and the edge of the clear window, each side
WIN_W, WIN_H = SCREEN_W + 2 * LCD_BORDER, SCREEN_H + 2 * LCD_BORDER   # clear window 50.6 x 75.6 (iphone3g: 50.57 x 75.50)
HOME_R, HOME_Z, HOME_DIMPLE = 5.0, -b + 9.8, 0.45
KEY_Y0, KEY_Y1, KEY_PROUD = 2.0, 4.1, 0.4      # keys span depth 2.0..4.1, 0.4 proud
LOCK_X0, LOCK_LEN = -a + 11.5, 9.8             # sleep key on the top edge, left seen from the front
VOL_Z1, VOL_LEN = b - 20.7, 20.0               # volume rocker on the left side: one pill-shaped key
ROCK_LOW, ROCK_FLAT, ROCK_RAMP = 0.08, 1.3, 3.1  # rocker dip: low for 1.3 mm each side of the middle, 3.1 mm ramps up
                                                 # to KEY_PROUD (the four lines inside the pill on the drawing's side view)
DOCK_W, DOCK_Y0, DOCK_Y1 = 22.1, 1.7, 4.9      # dock slot, bottom centre
JACK_X, JACK_Y, JACK_R, JACK_BORE = a - 10.9, 3.3, 2.1, 1.75
ANT_X0, ANT_X1, ANT_Z0, ANT_Z1 = a - 3.6 - 21.5, a - 3.6, b - 2.3 - 9.1, b - 2.3   # antenna window, back
# Back engraving, measured on the iFixit A1288 back photo (homography on the body outline, checked on the antenna
# window: within 0.7 mm) and the Commons A1318 back photo for the small text. z = centre height above the body centre.
LOGO_H, LOGO_Z = 11.5, 14.2           # Apple logo height (9.5 wide) / centre: 41.3 below the top
WORD_W, WORD_Z = 13.4, 0.5            # "iPod" width / centre: 55.0 below the top
BOX_W, BOX_H, BOX_Z = 10.9, 4.3, -26.5          # capacity box (first revision: the large box), centre 82.0 below the top
BOX_R, BOX_LINE, CAP_TEXT, CAP_H = 0.9, 0.28, "8GB", 2.0   # corner radius, line width, label, capital height
REG_L1 = "Designed by Apple in California   Assembled in China   Model No.: A1288"
REG_L2 = "EMC No.: 2341   FCC ID: BCGA1288   IC ID: 579C-A1288"     # no serial number: differs per unit
REG_W, REG_Z1, REG_Z2 = 34.8, -34.8, -36.3      # line 1 width (line 2: same letter size), line centres
MARKS_W, MARKS_H, MARKS_Z = 27.5, 4.1, -40.7    # regulatory mark row (height: the bin, the tallest mark)
SHEET_OFF, SHEET_STEP = 0.04, 1.5     # back sheets: height above the back, longest edge before they follow the curve

# ---- shape functions -------------------------------------------------------------------------------------------
def sdf(x, z):                        # inset distance from the rounded-rect outline, positive inside
    qx, qz = abs(x) - (a - R), abs(z) - (b - R)
    return R - (math.hypot(max(qx, 0), max(qz, 0)) + min(max(qx, qz), 0))

def roll(t):
    t = min(max(t, 0.0), 1.0)
    return (1 - (1 - t) ** ROLL_P) ** (1 / ROLL_P)

def depth(x, z):                      # back surface depth behind the front plane
    dome = (1 - min(abs(x) / a, 1) ** NX) * (1 - min(abs(z) / b, 1) ** NZ)
    ease = 1 - END_K * max(0.0, 1 - (b - abs(z)) / END_L) ** 3
    return YW + roll(sdf(x, z) / R) * (DOME_A + DOME_C * dome) * ease

def P(x, dep, z):                     # mm (x, depth, z) -> world mm
    return Vector((x, -D / 2 + dep, z))

def back_normal(x, z):                # exact normal of the back surface
    e = 1e-3
    gx = (depth(x + e, z) - depth(x - e, z)) / (2 * e)
    gz = (depth(x, z + e) - depth(x, z - e)) / (2 * e)
    return Vector((-gx, 1, -gz)).normalized()

def back_point(x, z, off=0.0):        # point on the back surface, moved `off` mm out along the normal
    return P(x, depth(x, z), z) + back_normal(x, z) * off

def edge_inset(dep, at):              # inset d at which the side surface is `dep` deep; at(d) -> (x, z)
    if dep <= YW:
        s = 1 - dep / YW
        return LIP_D * (1 - math.sqrt(max(0.0, 1 - s * s)))
    lo, hi = 0.0, R
    for _ in range(40):
        mid = (lo + hi) / 2
        if depth(*at(mid)) < dep: lo = mid
        else: hi = mid
    return (lo + hi) / 2

CORNER_N, SHORT_N, LONG_N = 20, 22, 46   # about 2 mm between points on the straight sides
def ring(d, f=1.0):                   # outline offset inward by d, then scaled by f; fixed point count and order
    r, ha, hb = R - d, a - d, b - d
    pts = []
    def arc(cx, cz, a0):
        for i in range(CORNER_N + 1):
            t = math.radians(a0 + 90 * i / CORNER_N)
            pts.append((cx + r * math.cos(t), cz + r * math.sin(t)))
    def line(p, q, n):
        for i in range(1, n):
            pts.append((p[0] + (q[0] - p[0]) * i / n, p[1] + (q[1] - p[1]) * i / n))
    arc(ha - r, hb - r, 0);       line((ha - r, hb), (-(ha - r), hb), SHORT_N)
    arc(-(ha - r), hb - r, 90);   line((-ha, hb - r), (-ha, -(hb - r)), LONG_N)
    arc(-(ha - r), -(hb - r), 180); line((-(ha - r), -hb), (ha - r, -hb), SHORT_N)
    arc(ha - r, -(hb - r), 270);  line((ha, -(hb - r)), (ha, hb - r), LONG_N)
    return [(x * f, z * f) for x, z in pts]

# ---- helpers ---------------------------------------------------------------------------------------------------
scene = bpy.context.scene
for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)
for coll in (bpy.data.meshes, bpy.data.materials, bpy.data.cameras, bpy.data.lights, bpy.data.curves):
    for blk in list(coll):
        coll.remove(blk)
col = bpy.data.collections.new("iPodTouch2G")
scene.collection.children.link(col)
for c in [c for c in scene.collection.children if c is not col]:
    scene.collection.children.unlink(c); bpy.data.collections.remove(c)

def material(name, color, metallic=0.0, rough=0.5, alpha=1.0, blended=False):
    m = bpy.data.materials.new(name); m.use_nodes = True
    s = m.node_tree.nodes["Principled BSDF"]
    s.inputs["Base Color"].default_value = (*color, 1)
    s.inputs["Metallic"].default_value = metallic
    s.inputs["Roughness"].default_value = rough
    s.inputs["Alpha"].default_value = alpha
    m.diffuse_color = (*color, alpha); m.metallic = metallic; m.roughness = rough
    if blended: m.surface_render_method = 'BLENDED'
    return m

M_STEEL = material("Steel_Mirror", (0.80, 0.80, 0.82), 1.0, 0.04)
M_CHROME = material("Chrome_Bezel", (0.86, 0.86, 0.88), 1.0, 0.07)
M_DARK = material("Port_Dark", (0.012, 0.012, 0.013), 0.0, 0.7)
M_GLASS = material("Glass_Black", (0.004, 0.004, 0.005), 0.0, 0.03)
M_DISPLAY = material("Display", (0.005, 0.005, 0.006), 0.0, 0.5)             # dark LCD, the app puts the screen here
M_SURROUND = material("LCD_Surround_Black", (0.001, 0.001, 0.001), 0.0, 1.0)   # as iphone3g lcd_surround: matte, no
M_SURROUND.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = 0.0   # specular
M_SGLASS = material("Glass", (0, 0, 0), 0.0, 0.02, alpha=0.25, blended=True)  # as siblings: drawn additive by the app
M_HOME = material("Button_Black", (0.005, 0.005, 0.0055), 0.0, 0.16)   # as iphone3g
M_ICON = material("Home_Icon", (0.20, 0.20, 0.21), 0.0, 0.45)   # as iphone3g HomeButton_Icon_Grey
M_KEY = material("Key_Black", (0.015, 0.015, 0.016), 0.0, 0.30)
M_ANT = material("Antenna_Plastic", (0.02, 0.02, 0.021), 0.0, 0.38)
M_ENGRAVE = material("Engraving", (0.62, 0.62, 0.63), 1.0, 0.42)
M_JACK = material("Jack_Plastic", (0.03, 0.03, 0.032), 0.0, 0.4)
M_TONGUE = material("Dock_Tongue", (0.05, 0.05, 0.052), 0.0, 0.5)

def new_object(name, verts, faces, mats, face_mats=None, smooth=False, sharp_rings=()):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], faces)
    for m in mats: me.materials.append(m)
    bm = bmesh.new(); bm.from_mesh(me)
    for i, f in enumerate(bm.faces):
        f.smooth = smooth
        if face_mats: f.material_index = face_mats[i]
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    for s in sharp_rings:
        s = set(s)
        for e in bm.edges:
            if e.verts[0].index in s and e.verts[1].index in s: e.smooth = False
    bm.to_mesh(me); bm.free()
    ob = bpy.data.objects.new(name, me); col.objects.link(ob)
    return ob

def face_towards(ob, direction):      # flip an open sheet so its faces look along `direction`
    bm = bmesh.new(); bm.from_mesh(ob.data)
    n = Vector((0, 0, 0))
    for f in bm.faces: n += f.normal * f.calc_area()
    if n.dot(Vector(direction)) < 0: bmesh.ops.reverse_faces(bm, faces=bm.faces[:])
    bm.to_mesh(ob.data); bm.free()

def strip(i0, i1, n):                 # quads between two closed rings of n verts starting at i0 / i1
    return [(i0 + k, i0 + (k + 1) % n, i1 + (k + 1) % n, i1 + k) for k in range(n)]

# ---- body: steel back + chrome bezel, one closed mesh ------------------------------------------------------------
# Rings from the glass edge out to the widest line and round the edge roll to inset R, where the corner arcs shrink
# to a point; inside that, the 42.9 x 92.0 rectangle is a regular grid. So the mirror back has no long thin faces and
# no fan: corners are polar patches, the middle is an even 2 mm grid.
verts, faces, fmat, rings = [], [], [], []
welded = {}                           # inset-R ring and grid share their points (corner arcs collapse to one)
def vert(x, z, dep=None, weld=False):
    key = (round(x, 5), round(z, 5))
    if weld and key in welded: return welded[key]
    verts.append(P(x, depth(x, z) if dep is None else dep, z))
    if weld: welded[key] = len(verts) - 1
    return len(verts) - 1
def add_ring(pts, dep=None, weld=False):
    rings.append([vert(x, z, dep, weld) for x, z in pts])
def add_face(idx, mat):               # drops repeated points (collapsed corners)
    f = [v for k, v in enumerate(idx) if v != idx[k - 1]]
    if len(f) >= 3: faces.append(tuple(f)); fmat.append(mat)
STEEL, CHROME, DARK = 0, 1, 2
ring_mats = []                        # material of the strip that ends at each ring
add_ring(ring(GLASS_D), CAP_Y)                                   # 0 hidden floor edge
add_ring(ring(GLASS_D), 0.0); ring_mats.append(DARK)             # 1 lip inner edge
add_ring(ring(LIP_D), 0.0); ring_mats.append(CHROME)             # 2 lip outer edge
FLARE = (75, 60, 45, 30, 15)
for k, phi in enumerate(FLARE):                                  # flare: quarter ellipse out to the widest line
    add_ring(ring(LIP_D * (1 - math.cos(math.radians(phi)))), YW * (1 - math.sin(math.radians(phi))))
    ring_mats.append(CHROME if k < 3 else STEEL)
add_ring(ring(0.0), YW); ring_mats.append(STEEL)                 # widest line
ROLL_N = 18
for k in range(1, ROLL_N + 1):                                   # edge roll: even steps along the profile curve
    c = math.cos(math.radians(90 * k / ROLL_N)) if k < ROLL_N else 0.0
    add_ring(ring(R * (1 - c ** (2 / ROLL_P))), weld=(k == ROLL_N)); ring_mats.append(STEEL)
N = len(rings[0])
for i in range(len(rings) - 1):
    for k in range(N):
        add_face((rings[i][k], rings[i][(k + 1) % N], rings[i + 1][(k + 1) % N], rings[i + 1][k]), ring_mats[i])
gx = [-(a - R) + 2 * (a - R) * i / SHORT_N for i in range(SHORT_N + 1)]
gz = [-(b - R) + 2 * (b - R) * j / LONG_N for j in range(LONG_N + 1)]
grid = [[vert(x, z, weld=True) for z in gz] for x in gx]
assert len(verts) == sum(len(set(r)) for r in rings) + (SHORT_N - 1) * (LONG_N - 1), "grid edge does not meet the last ring"
for i in range(SHORT_N):
    for j in range(LONG_N):
        add_face((grid[i][j], grid[i + 1][j], grid[i + 1][j + 1], grid[i][j + 1]), STEEL)
# Hidden floor under the glass, with the LCD well sunk into it (the lcd_surround tray sits inside the well).
WELL_W, WELL_H, WELL_Y = WIN_W / 2 + 0.1, WIN_H / 2 + 0.1, PIT_Y + 0.05
well = [(-WELL_W, -WELL_H), (WELL_W, -WELL_H), (WELL_W, WELL_H), (-WELL_W, WELL_H)]
wt = [vert(x, z, CAP_Y) for x, z in well]; wb = [vert(x, z, WELL_Y) for x, z in well]
fl_idx = rings[0] + wt
for t in tessellate_polygon([[Vector((verts[i].x, verts[i].z, 0)) for i in rings[0]], [Vector((x, z, 0)) for x, z in well]]):
    faces.append(tuple(fl_idx[k] for k in t)); fmat.append(DARK)
for k in range(4):
    faces.append((wt[k], wt[(k + 1) % 4], wb[(k + 1) % 4], wb[k])); fmat.append(DARK)
faces.append(tuple(wb)); fmat.append(DARK)
body = new_object("Body", verts, faces, [M_STEEL, M_CHROME, M_DARK], fmat, smooth=True,
                  sharp_rings=(rings[0], rings[1]))
clean = body.copy(); clean.data = body.data.copy()               # normals source after the port cuts (not linked)

# ---- port cuts: dock slot, headphone jack -------------------------------------------------------------------------
cv, cf = [], []
def prism(profile, z0, z1):           # profile: [(x, depth)], extruded along z
    i0 = len(cv); n = len(profile)
    cv.extend(P(x, dp, z0) for x, dp in profile); cv.extend(P(x, dp, z1) for x, dp in profile)
    cf.extend((i0 + k, i0 + (k + 1) % n, i0 + n + (k + 1) % n, i0 + n + k) for k in range(n))
    cf.append(tuple(range(i0, i0 + n))); cf.append(tuple(range(i0 + n, i0 + 2 * n)))
def circle(cx, cy, r, n):
    return [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]
def rrect2(x0, x1, y0, y1, r, n=4):
    pts = []
    for cx, cy, a0 in ((x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180), (x1 - r, y0 + r, 270)):
        for i in range(n + 1):
            t = math.radians(a0 + 90 * i / n); pts.append((cx + r * math.cos(t), cy + r * math.sin(t)))
    return pts
DOCK_POCKET = 3.5
prism(rrect2(-DOCK_W / 2, DOCK_W / 2, DOCK_Y0, DOCK_Y1, 0.6), -b - 1, -b + DOCK_POCKET)
prism(circle(JACK_X, JACK_Y, JACK_R, 28), -b - 1, -b + 4.2)
cutter = new_object("cutter", cv, cf, [M_DARK])
mod = body.modifiers.new("ports", 'BOOLEAN')
mod.operation = 'DIFFERENCE'; mod.solver = 'EXACT'; mod.object = cutter; mod.material_mode = 'TRANSFER'
bpy.context.view_layer.update()
dg = bpy.context.evaluated_depsgraph_get()
cut_mesh = bpy.data.meshes.new_from_object(body.evaluated_get(dg))
body.modifiers.clear(); old = body.data; body.data = cut_mesh; cut_mesh.name = "Body"; bpy.data.meshes.remove(old)
bpy.data.objects.remove(cutter)
bm = bmesh.new(); bm.from_mesh(body.data)
bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4 and f.material_index != DARK])
bm.to_mesh(body.data); bm.free()

# ---- front: black glass with the Home well, display stack --------------------------------------------------------
HOLE_R, HOLE_N = HOME_R + 0.04, 48      # hairline seam: button sits flush in the glass
outer = ring(GLASS_D)
hole = [(HOLE_R * math.cos(2 * math.pi * k / HOLE_N), HOME_Z + HOLE_R * math.sin(2 * math.pi * k / HOLE_N))
        for k in range(HOLE_N)]
window = [(-WIN_W / 2, -WIN_H / 2), (WIN_W / 2, -WIN_H / 2), (WIN_W / 2, WIN_H / 2), (-WIN_W / 2, WIN_H / 2)]
gv = [P(x, GLASS_Y, z) for x, z in outer + hole + window]         # black glass: holes for the Home button and the screen
tris = tessellate_polygon([[Vector((x, z, 0)) for x, z in loop] for loop in (outer, hole, window)])
gf = [tuple(t) for t in tris]; gm = [0] * len(gf)
w0 = len(gv); gv += [P(x, CAP_Y, z) for x, z in hole]             # well wall down to the hidden floor
gf += [(N + k, N + (k + 1) % HOLE_N, w0 + (k + 1) % HOLE_N, w0 + k) for k in range(HOLE_N)]; gm += [1] * HOLE_N
glass = new_object("FrontGlass_Black", gv, gf, [M_GLASS, M_DARK], gm)
bm = bmesh.new(); bm.from_mesh(glass.data)                        # glass faces -Y, well wall faces the button
for f in bm.faces:
    if f.material_index == 0:
        if f.normal.y > 0: f.normal_flip()
    else:
        c = f.calc_center_median()
        if f.normal.dot(Vector((c.x, 0, c.z - HOME_Z))) > 0: f.normal_flip()
        f.smooth = True
bm.to_mesh(glass.data); bm.free()

def quad(name, w, h, dep, mat, uv=False):
    ob = new_object(name, [P(-w / 2, dep, -h / 2), P(w / 2, dep, -h / 2), P(w / 2, dep, h / 2), P(-w / 2, dep, h / 2)],
                    [(0, 1, 2, 3)], [mat])
    face_towards(ob, (0, -1, 0))
    if uv:
        layer = ob.data.uv_layers.new(name="UVMap")
        for loop in ob.data.loops:
            co = ob.data.vertices[loop.vertex_index].co
            layer.data[loop.index].uv = ((co.x + w / 2) / w, (co.z + h / 2) / h)
    return ob
# Screen stack as on iphone3g / iphone3gs: the clear window (screen_glass) is 0.35 mm larger than the display on each
# side and lies in the glass plane; the display sits 1.05 mm behind the glass front. The border round the display and
# the window wall (the 1 mm edge of the glass) are matt black: lcd_surround, a tray from the glass plane down to just
# behind the display. Matt, not glass: a glossy wall catches the lights as a bright hairline round the screen.
display = quad("display", SCREEN_W, SCREEN_H, DISP_Y, M_DISPLAY, uv=True)
quad("screen_glass", WIN_W, WIN_H, GLASS_Y, M_SGLASS, uv=True)
sv = [P(x, dep, z) for dep in (GLASS_Y, PIT_Y) for x, z in window]
surround = new_object("lcd_surround", sv, strip(0, 4, 4) + [(4, 5, 6, 7)], [M_SURROUND])
bm = bmesh.new(); bm.from_mesh(surround.data)                     # walls face the screen centre, floor faces -Y
for f in bm.faces:
    c = f.calc_center_median()
    want = Vector((0, -1, 0)) if abs(f.normal.y) > 0.5 else Vector((-c.x, 0, -c.z))
    if f.normal.dot(want) < 0: f.normal_flip()
bm.to_mesh(surround.data); bm.free()

# ---- Home button: the iphone3g sibling's own button (same dish and glyph), scaled to the 2G's dia 10.0 -----------
# Appended from 3d/iphone3g/iphone3g.blend so the Home button looks the same as on the iPhone 3G/3GS models.
SIB = os.path.normpath(os.path.join(HERE, "..", "..", "..", "iphone3g", "iphone3g.blend"))
if not os.path.exists(SIB):
    SIB = os.path.normpath(os.path.join(HERE, "..", "..", "iphone3g", "iphone3g.blend"))   # run from 3d/ipodtouch2g/scripts
with bpy.data.libraries.load(SIB, link=False) as (src, dst):
    dst.objects = ["home_button"]
sib = dst.objects[0]
me = sib.data.copy(); me.name = "home_button"
def world(o):                                                      # not in a scene: walk the parent chain by hand
    return world(o.parent) @ o.matrix_parent_inverse @ o.matrix_basis if o.parent else o.matrix_basis
me.transform(world(sib))                                           # sibling world units
me.transform(Matrix.Scale(MM_PER_UNIT, 4))                         # -> mm
xs = [v.co.x for v in me.vertices]; zs = [v.co.z for v in me.vertices]
cx, cz = (min(xs) + max(xs)) / 2, (min(zs) + max(zs)) / 2
r3 = (max(xs) - min(xs)) / 2
front = min(v.co.y for v in me.vertices)                           # rim, flush with the glass
k = HOME_R / r3
me.transform(Matrix.Translation((0, P(0, GLASS_Y, 0).y, HOME_Z)) @ Matrix.Diagonal((k, 1, k, 1)) @
             Matrix.Translation((-cx, -front, -cz)))
sm = sib.data
bpy.data.objects.remove(sib); bpy.data.meshes.remove(sm)          # free the name, else the export says home_button_001
me.name = "home_button"
home = bpy.data.objects.new("home_button", me); col.objects.link(home)

# ---- keys ------------------------------------------------------------------------------------------------------
def key(name, origin, U, V, Nn, L, Wd, proud0, proud1, round0, round1, sink=1.0, bev=0.15, n=8):
    r = Wd / 2
    out = []
    if round1: out += [(L / 2 - r + r * math.cos(math.radians(t)), r * math.sin(math.radians(t))) for t in [-90 + 180 * i / n for i in range(n + 1)]]
    else: out += [(L / 2, -r), (L / 2, r)]
    if round0: out += [(-L / 2 + r + r * math.cos(math.radians(t)), r * math.sin(math.radians(t))) for t in [90 + 180 * i / n for i in range(n + 1)]]
    else: out += [(-L / 2, r), (-L / 2, -r)]
    proud = lambda u: proud0 + (proud1 - proud0) * (u + L / 2) / L
    def top(u, v):
        e = max(0.0, (abs(u) - (L / 2 - r)) / r)
        return (u - math.copysign(bev * e, u), v * (r - bev) / r)
    kv, m = [], len(out)
    kv += [origin + U * u + V * v - Nn * sink for u, v in out]
    kv += [origin + U * u + V * v + Nn * (proud(u) - bev) for u, v in out]
    kv += [origin + U * tu + V * tv + Nn * proud(u) for (u, v), (tu, tv) in zip(out, [top(u, v) for u, v in out])]
    kf = strip(0, m, m) + strip(m, 2 * m, m) + [tuple(range(2 * m, 3 * m))]
    ob = new_object(name, kv, kf, [M_KEY], smooth=True, sharp_rings=(range(2 * m, 3 * m),))
    bm = bmesh.new(); bm.from_mesh(ob.data)                       # open at the buried end: orient away from the axis
    for f in bm.faces:
        c = f.calc_center_median() - origin
        radial = c - U * min(max(c.dot(U), -(L / 2 - r)), L / 2 - r) + Nn * sink
        if f.normal.dot(radial) < 0: f.normal_flip()
    bm.to_mesh(ob.data); bm.free()
    return ob

def side_frame(at, outward):          # surface point + frame for a key centred between KEY_Y0 and KEY_Y1
    pt = lambda dep: (lambda d: P(at(d)[0], dep, at(d)[1]))(edge_inset(dep, at))
    p0, p1 = pt(KEY_Y0 + 0.05), pt(KEY_Y1)
    V = (p1 - p0).normalized()
    return pt((KEY_Y0 + KEY_Y1) / 2), V
KEY_W = KEY_Y1 - KEY_Y0
lx = LOCK_X0 + LOCK_LEN / 2
o, V = side_frame(lambda d: (lx, b - d), (0, 0, 1)); U = Vector((1, 0, 0)); Nn = U.cross(V)
if Nn.z < 0: Nn = -Nn
key("lock_button", o, U, V, Nn, LOCK_LEN, KEY_W, KEY_PROUD, KEY_PROUD, True, True)
# Volume rocker: one pill-shaped key, 20.0 long, raised 0.4 at both ends and dipping to ROCK_LOW in the middle (as the
# drawing's side view and the iFixit photo show). Two nodes for the app's press animation: the halves meet at the
# middle with no gap, each closed there by a flat face that only shows while its neighbour is pressed in.
def rocker_half(name, origin, U, V, Nn, sgn, bev=0.15, sink=1.0, n=8):
    r, L = KEY_W / 2, VOL_LEN / 2
    def proud(u):
        t = min(max((u - ROCK_FLAT) / ROCK_RAMP, 0.0), 1.0)
        return ROCK_LOW + (KEY_PROUD - ROCK_LOW) * t * t * (3 - 2 * t)
    us = [0.0, ROCK_FLAT] + [ROCK_FLAT + ROCK_RAMP * i / 8 for i in range(1, 9)] + [L - r]
    arc = [math.pi * i / n for i in range(1, n)]
    out = [(u, -r) for u in us] + [(L - r + r * math.sin(t), -r * math.cos(t)) for t in arc] + [(u, r) for u in reversed(us)]
    ins = [(u, -(r - bev)) for u in us] + [(L - r + (r - bev) * math.sin(t), -(r - bev) * math.cos(t)) for t in arc] \
        + [(u, r - bev) for u in reversed(us)]
    m, nu = len(out), len(us)
    at = lambda u, v, h: origin + U * (sgn * u) + V * v + Nn * h
    kv = [at(u, v, -sink) for u, v in out] + [at(u, v, proud(min(u, L - r)) - bev) for u, v in out] \
       + [at(u, v, proud(min(u, L - r))) for u, v in ins]
    kf = [(i0 + k, i0 + k + 1, i0 + m + k + 1, i0 + m + k) for i0 in (0, m) for k in range(m - 1)]     # walls, bevel
    kf += [(2 * m + i, 2 * m + i + 1, 3 * m - 2 - i, 3 * m - 1 - i) for i in range(nu - 1)]            # top, across
    kf.append(tuple(range(2 * m + nu - 1, 3 * m - nu + 1)))                                           # top, round end
    kf.append((0, m, 2 * m, 3 * m - 1, 2 * m - 1, m - 1))                                             # face at the middle
    ob = new_object(name, kv, kf, [M_KEY], smooth=True)
    bm = bmesh.new(); bm.from_mesh(ob.data); bm.verts.ensure_lookup_table()
    cap = {0, m, 2 * m, 3 * m - 1, 2 * m - 1, m - 1}
    for f in bm.faces:
        if {v.index for v in f.verts} == cap:
            want = U * -sgn; f.smooth = False
        else:
            c = f.calc_center_median() - origin
            want = c - U * (sgn * min(max(c.dot(U) * sgn, 0.0), L - r)) + Nn * sink     # away from the buried axis
        if f.normal.dot(want) < 0: f.normal_flip()
    for e in bm.edges:                                               # crisp rim round the top face
        i, j = sorted(v.index for v in e.verts)
        if i >= 2 * m and j - i == 1: e.smooth = False
    bm.to_mesh(ob.data); bm.free()
    return ob
o, V = side_frame(lambda d: (-(a - d), VOL_Z1 - VOL_LEN / 2), (-1, 0, 0)); U = Vector((0, 0, 1)); Nn = U.cross(V)
if Nn.x > 0: Nn = -Nn
rocker_half("volume_up", o, U, V, Nn, 1)
rocker_half("volume_down", o, U, V, Nn, -1)

# ---- back: antenna window, Apple logo, iPod wordmark, capacity box, small text, regulatory marks ---------------------
ar = (ANT_Z1 - ANT_Z0) / 2; azc = (ANT_Z0 + ANT_Z1) / 2
cols, ROWS = [], 8
xs = [ANT_X0 + ar * (1 - math.cos(math.radians(t))) for t in (4, 12, 22, 34, 46, 58, 70, 80, 90)]
nmid = 10
xs += [ANT_X0 + ar + (ANT_X1 - ANT_X0 - 2 * ar) * i / nmid for i in range(1, nmid)]
xs += [ANT_X1 - ar * (1 - math.cos(math.radians(t))) for t in (90, 80, 70, 58, 46, 34, 22, 12, 4)]
av, af = [], []
for x in xs:
    e = max(0.0, ANT_X0 + ar - x, x - (ANT_X1 - ar))
    hh = math.sqrt(max(ar * ar - e * e, 0))
    av += [back_point(x, azc - hh + 2 * hh * j / ROWS, 0.04) for j in range(ROWS + 1)]
for i in range(len(xs) - 1):
    for j in range(ROWS):
        p = i * (ROWS + 1) + j
        af.append((p, p + 1, p + ROWS + 2, p + ROWS + 1))
ant = new_object("AntennaWindow", av, af, [M_ANT], smooth=True)
face_towards(ant, (0, 1, 0))

NUM = r'[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?'
def arc_segs(p0, rx, ry, phi, large, sweep, p1):   # SVG elliptical arc -> cubic segments (SVG 1.1, F.6.5)
    if (p1 - p0).length < 1e-12 or rx == 0 or ry == 0: return []
    rx, ry = abs(rx), abs(ry); cp, sn = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (p0.x - p1.x) / 2, (p0.y - p1.y) / 2
    x1, y1 = cp * dx + sn * dy, -sn * dx + cp * dy
    lam = (x1 / rx) ** 2 + (y1 / ry) ** 2
    if lam > 1: rx *= math.sqrt(lam); ry *= math.sqrt(lam)
    q = max(0.0, (rx * ry) ** 2 - (rx * y1) ** 2 - (ry * x1) ** 2) / ((rx * y1) ** 2 + (ry * x1) ** 2)
    co = math.sqrt(q) * (-1 if large == sweep else 1)
    cx1, cy1 = co * rx * y1 / ry, -co * ry * x1 / rx
    cx, cy = cp * cx1 - sn * cy1 + (p0.x + p1.x) / 2, sn * cx1 + cp * cy1 + (p0.y + p1.y) / 2
    t0 = math.atan2((y1 - cy1) / ry, (x1 - cx1) / rx); t1 = math.atan2((-y1 - cy1) / ry, (-x1 - cx1) / rx)
    dt = t1 - t0
    if sweep and dt < 0: dt += 2 * math.pi
    if not sweep and dt > 0: dt -= 2 * math.pi
    n = max(1, math.ceil(abs(dt) / (math.pi / 2) - 1e-9)); h = dt / n; k = 4 / 3 * math.tan(h / 4)
    pt = lambda t: Vector((cx + rx * math.cos(t) * cp - ry * math.sin(t) * sn, cy + rx * math.cos(t) * sn + ry * math.sin(t) * cp))
    dv = lambda t: Vector((-rx * math.sin(t) * cp - ry * math.cos(t) * sn, -rx * math.sin(t) * sn + ry * math.cos(t) * cp))
    out = []
    for j in range(n):
        a0, a1 = t0 + j * h, t0 + (j + 1) * h
        out.append((pt(a0), pt(a0) + dv(a0) * k, pt(a1) - dv(a1) * k, pt(a1)))
    out[0] = (p0.copy(),) + out[0][1:]; out[-1] = out[-1][:3] + (p1.copy(),)
    return out

def parse_path(d):                    # SVG path (M L H V C S A Z, abs/rel) -> subpaths of cubic segments
    toks = re.findall(r'[MmLlHhVvCcSsAaZz]|' + NUM, d)
    subs, segs, cur, start, prev_c2, cmd, i = [], [], Vector((0, 0)), Vector((0, 0)), None, None, 0
    def num():
        nonlocal i
        v = float(toks[i]); i += 1; return v
    def line_to(p):
        nonlocal cur, prev_c2
        if (p - cur).length > 1e-9: segs.append((cur.copy(), cur + (p - cur) / 3, cur + (p - cur) * 2 / 3, p.copy()))
        cur = p.copy(); prev_c2 = None
    while i < len(toks):
        if re.fullmatch(r'[A-Za-z]', toks[i]): cmd = toks[i]; i += 1
        rel = cmd.islower(); c = cmd.lower()
        if c == 'z':
            line_to(start)
            if segs: subs.append(segs)
            segs = []; continue
        if c == 'm':
            p = Vector((num(), num()))
            if rel: p += cur
            if segs: subs.append(segs)
            segs = []; cur = p; start = p.copy(); prev_c2 = None
            cmd = 'l' if rel else 'L'
        elif c == 'l':
            p = Vector((num(), num())); line_to(p + cur if rel else p)
        elif c == 'h':
            x = num(); line_to(Vector((x + cur.x if rel else x, cur.y)))
        elif c == 'v':
            y = num(); line_to(Vector((cur.x, y + cur.y if rel else y)))
        elif c == 'a':
            rx, ry, phi, large, sweep = num(), num(), num(), num(), num(); p = Vector((num(), num()))
            if rel: p += cur
            segs.extend(arc_segs(cur, rx, ry, phi, bool(large), bool(sweep), p)); cur = p.copy(); prev_c2 = None
        elif c in 'cs':
            if c == 'c':
                c1 = Vector((num(), num()))
                if rel: c1 += cur
            else:
                c1 = cur * 2 - prev_c2 if prev_c2 is not None else cur.copy()
            c2 = Vector((num(), num())); p = Vector((num(), num()))
            if rel: c2 += cur; p += cur
            segs.append((cur.copy(), c1, c2, p.copy())); cur = p.copy(); prev_c2 = c2
    if segs: subs.append(segs)
    return subs

# Back engravings are thin sheets SHEET_OFF above the steel, drawn flat in mm as read from behind (x right, y up,
# origin on the body centreline at height zc), cut along a SHEET_STEP grid so they follow the curve, then laid on.
def sheet(name, fv, ff, zc, mat=None):
    bm = bmesh.new()
    bv = [bm.verts.new((x, y, 0.0)) for x, y in fv]
    for f in ff:
        try: bm.faces.new([bv[i] for i in f])
        except ValueError: pass
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-4)
    for axis in (0, 1):
        lo = min(v.co[axis] for v in bm.verts); hi = max(v.co[axis] for v in bm.verts)
        k = math.floor(lo / SHEET_STEP) + 1
        while k * SHEET_STEP < hi - 1e-3:
            co = Vector((0, 0, 0)); co[axis] = k * SHEET_STEP; no = Vector((0, 0, 0)); no[axis] = 1
            bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], dist=1e-5, plane_co=co, plane_no=no)
            k += 1
    bm.normal_update()
    for f in bm.faces:
        if f.normal.z < 0: f.normal_flip()
        f.smooth = True
    for v in bm.verts:                                            # read from the back: image right = -X
        v.co = back_point(-v.co.x, zc + v.co.y, SHEET_OFF)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    me.materials.append(mat or M_ENGRAVE)
    ob = bpy.data.objects.new(name, me); col.objects.link(ob)
    face_towards(ob, (0, 1, 0))
    SHEETS.append(name)
    return ob
SHEETS = []

def curve_mesh(cu):                   # filled 2D curve / text -> flat (verts, faces)
    tmp = bpy.data.objects.new("_tmp_curve", cu); col.objects.link(tmp)
    bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(tmp.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    out = [(v.co.x, v.co.y) for v in me.vertices], [tuple(p.vertices) for p in me.polygons]
    bpy.data.objects.remove(tmp); bpy.data.curves.remove(cu); bpy.data.meshes.remove(me)
    return out

def svg_logo(svg, npaths, size_mm, by_height):
    text = open(os.path.join(HERE, "logos", svg)).read()
    subs = [s for d in re.findall(r'\sd="([^"]+)"', text)[:npaths] for s in parse_path(d)]
    pts = [p for s in subs for seg in s for p in seg]
    x0, x1 = min(p.x for p in pts), max(p.x for p in pts); y0, y1 = min(p.y for p in pts), max(p.y for p in pts)
    k = size_mm / ((y1 - y0) if by_height else (x1 - x0))
    T = lambda p: ((p.x - (x0 + x1) / 2) * k, -(p.y - (y0 + y1) / 2) * k, 0)
    cu = bpy.data.curves.new("_logo", 'CURVE'); cu.dimensions = '2D'; cu.fill_mode = 'BOTH'; cu.resolution_u = 8
    for s in subs:
        sp = cu.splines.new('BEZIER'); sp.bezier_points.add(len(s) - 1); sp.use_cyclic_u = True
        for j, seg in enumerate(s):
            bp = sp.bezier_points[j]
            bp.co = T(seg[0]); bp.handle_right = T(seg[1]); bp.handle_left = T(s[j - 1][2])
            bp.handle_left_type = bp.handle_right_type = 'FREE'
    print("REPORT %s drawn %.2f x %.2f mm" % (svg, (x1 - x0) * k, (y1 - y0) * k))
    return curve_mesh(cu)
sheet("Logo_Apple", *svg_logo("apple_logo.svg", 1, LOGO_H, True), LOGO_Z)
sheet("Logo_iPod", *svg_logo("ipod_touch_logotype.svg", 4, WORD_W, False), WORD_Z)   # first 4 paths = "iPod"

# Small text: Inter (SIL Open Font License 1.1), the copy that ships inside Blender. Apple's own face here is Myriad.
FONT = bpy.data.fonts.load(os.path.join(bpy.utils.system_resource('DATAFILES'), "fonts", "Inter.woff2"))
def text_flat(s):                     # -> verts, faces, (x0, x1, y0, y1) at Blender's size 1
    cu = bpy.data.curves.new("_text", 'FONT'); cu.body = s; cu.font = FONT; cu.resolution_u = 3
    v, f = curve_mesh(cu)
    return v, f, (min(p[0] for p in v), max(p[0] for p in v), min(p[1] for p in v), max(p[1] for p in v))

class Flat:                           # collects flat polygons
    def __init__(self): self.v, self.f = [], []
    def poly(self, pts):
        i = len(self.v); self.v += list(pts); self.f.append(tuple(range(i, i + len(pts))))
    def band(self, p, q, closed=False):                           # quads between two point rows
        n = len(p)
        for k in range(n if closed else n - 1):
            self.poly([p[k], p[(k + 1) % n], q[(k + 1) % n], q[k]])
    def stroke(self, pts, w, closed=False):                       # line of width w along pts, mitred
        n = len(pts); L, Rr = [], []
        for k, (x, y) in enumerate(pts):
            pa = pts[k - 1] if (closed or k > 0) else pts[k]; pb = pts[(k + 1) % n] if (closed or k < n - 1) else pts[k]
            d0 = Vector((x - pa[0], y - pa[1])); d1 = Vector((pb[0] - x, pb[1] - y))
            d0 = d0.normalized() if d0.length > 1e-9 else d1.normalized(); d1 = d1.normalized() if d1.length > 1e-9 else d0
            t = d0 + d1; t = t.normalized() if t.length > 1e-6 else d1
            nrm = Vector((-t.y, t.x)); m = (w / 2) / max(t.dot(d1), 0.35)
            L.append((x + nrm.x * m, y + nrm.y * m)); Rr.append((x - nrm.x * m, y - nrm.y * m))
        self.band(L, Rr, closed)
    def arc(self, cx, cy, r, a0, a1, w, n=None):                  # degrees, counter-clockwise from +x
        n = n or max(6, int(abs(a1 - a0) / 9))
        full = abs(a1 - a0) >= 360 - 1e-6
        pts = [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)), cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / n)))
               for k in range(n if full else n + 1)]
        self.stroke(pts, w, closed=full)
    def disc(self, cx, cy, r, n=12):
        self.poly([(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)])
    def text(self, s, cx, cy, k=None, width=None, height=None):   # centred on (cx, cy); returns the scale used
        v, f, (x0, x1, y0, y1) = text_flat(s)
        k = k or (width / (x1 - x0) if width else height / (y1 - y0))
        i = len(self.v)
        self.v += [((x - (x0 + x1) / 2) * k + cx, (y - (y0 + y1) / 2) * k + cy) for x, y in v]
        self.f += [tuple(i + j for j in face) for face in f]
        return k, (x1 - x0) * k, (y1 - y0) * k

fl = Flat()                           # capacity box
fl.band(rrect2(-BOX_W / 2, BOX_W / 2, -BOX_H / 2, BOX_H / 2, BOX_R, 6),
        rrect2(-BOX_W / 2 + BOX_LINE, BOX_W / 2 - BOX_LINE, -BOX_H / 2 + BOX_LINE, BOX_H / 2 - BOX_LINE, BOX_R - BOX_LINE, 6), closed=True)
fl.text(CAP_TEXT, 0, 0, height=CAP_H)
sheet("Text_Capacity_" + CAP_TEXT, fl.v, fl.f, BOX_Z)

fl = Flat()                           # two text lines
k1, w1, h1 = fl.text(REG_L1, 0, 0, width=REG_W)
_, w2, _ = fl.text(REG_L2, 0, REG_Z2 - REG_Z1, k=k1)
print("REPORT text lines: %.2f and %.2f mm wide, letters %.2f mm high (Inter, size %.3f)" % (w1, w2, h1, k1))
sheet("Text_Regulatory", fl.v, fl.f, REG_Z1)

# Regulatory marks, left to right as on the A1318 photo: FCC, crossed-out bin, C-tick with supplier code, CE, alert
# sign. On the device they are engraved as outlines of the artwork (line about 0.13 mm), so each SVG's contours are
# drawn as thin lines. FCC, bin and CE are the real marks (logos/*.svg, see credits.txt); the alert sign is a plain
# circled exclamation mark SVG; there is no free C-tick SVG, so that one stays drawn by hand.
# Laid out in the A1318 row's mm (28.2 wide; sizes and centres measured on that photo), scaled to MARKS_W.
MARK_LINE = 0.13
def svg_paths(svg):                   # -> one list of subpaths per <path>
    text = open(os.path.join(HERE, "logos", svg)).read()
    return [parse_path(d) for d in re.findall(r'\sd="([^"]+)"', text)]
def flatten(sub, tol):                # cubic segments -> points (no repeated end point), chord error under tol
    pts = []
    for p0, c1, c2, p1 in sub:
        dev = max((c1 - (p0 + (p1 - p0) / 3)).length, (c2 - (p0 + (p1 - p0) * 2 / 3)).length)
        n = max(1, min(24, math.ceil(math.sqrt(dev * 0.75 / tol))))
        for j in range(n):
            t = j / n; u = 1 - t
            pts.append(p0 * u ** 3 + c1 * 3 * u * u * t + c2 * 3 * u * t * t + p1 * t ** 3)
    pts.append(sub[-1][3].copy())
    out = []
    for q in pts:
        if not out or (q - out[-1]).length > 1e-6: out.append(q)
    closed = len(out) > 2 and (out[0] - out[-1]).length < 1e-6
    if closed: out.pop()
    return out, closed
def side(pts, off, closed):           # polyline moved `off` to its left (round shapes and straight lines only)
    n = len(pts); out = []
    for k, p in enumerate(pts):
        pa = pts[k - 1] if (closed or k > 0) else p; pb = pts[(k + 1) % n] if (closed or k < n - 1) else p
        t = (pb - pa).normalized()
        out.append(p + Vector((-t.y, t.x)) * off)
    return out
def mark(fl, svg, cx, height, skip=(), stroke=None):
    """Draws the outline of an SVG's shapes, `height` mm high, centred on (cx, 0). `stroke`: the SVG draws centre lines
    of that width (in its own units) instead of filled shapes; they are widened first. `skip`: subpath numbers left out."""
    subs = [s for path in svg_paths(svg) for s in path]
    subs = [s for i, s in enumerate(subs) if i not in skip and i - len(subs) not in skip]
    ys = [p.y for s in subs for seg in s for p in (seg[0], seg[3])]
    fine = [flatten(s, 0.004 * (max(ys) - min(ys)) / height) for s in subs]       # chord error about 0.004 mm
    shapes = []                                                   # closed point loops, SVG units
    for pts, closed in fine:
        if stroke is None:
            if len(pts) > 2: shapes.append(pts)
        elif closed:
            shapes.append(side(pts, stroke / 2, True)); shapes.append(side(pts, -stroke / 2, True))
        else:                                                     # straight line with round caps
            p, q = pts[0], pts[-1]; d = (q - p).normalized(); nrm = Vector((-d.y, d.x)); r = stroke / 2; cap = []
            for j in range(13): cap.append(q + (nrm * math.cos(math.pi * j / 12) + d * math.sin(math.pi * j / 12)) * r)
            for j in range(13): cap.append(p + (-nrm * math.cos(math.pi * j / 12) - d * math.sin(math.pi * j / 12)) * r)
            shapes.append(cap)
    xs = [p.x for sh in shapes for p in sh]; ys = [p.y for sh in shapes for p in sh]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    k = (height - MARK_LINE) / (y1 - y0)                          # the line's own width counts in the height
    for sh in shapes:
        fl.stroke([((p.x - (x0 + x1) / 2) * k + cx, -(p.y - (y0 + y1) / 2) * k) for p in sh], MARK_LINE, closed=True)
    w = (x1 - x0) * k + MARK_LINE
    print("REPORT mark %-26s %.2f x %.2f mm at x %.2f, %d outlines" % (svg, w, height, cx, len(shapes)))
    return w

fl = Flat()
mark(fl, "fcc_symbol.svg", -11.45, 3.5)
mark(fl, "weee_symbol.svg", -5.85, 4.2, skip=(-1,))            # last subpath = the bar; no bar under the bin on the device
# C-tick, drawn by hand (outline of a disc with a tick-shaped notch that runs out through the rim at the top right).
CT, CTR, CTW = -1.35, 1.8, 0.5                                   # centre x, disc radius, notch width
ta, tb = Vector((-0.57 * CTR, 0.03 * CTR)), Vector((-0.10 * CTR, -0.50 * CTR))     # short arm tip, elbow
td = Vector((0.563, 0.826)); tc = tb + td * (-tb.dot(td) + math.sqrt(tb.dot(td) ** 2 - tb.length_squared + CTR * CTR))  # rim
d0 = (tb - ta).normalized(); n0, n1 = Vector((-d0.y, d0.x)), Vector((-td.y, td.x))
mit = (n0 + n1).normalized(); mit *= (CTW / 2) / mit.dot(n1)
notch = [tc + n1 * CTW / 2, tb + mit, ta + n0 * CTW / 2, ta - n0 * CTW / 2, tb - mit, tc - n1 * CTW / 2]
fl.stroke([(CT + p.x, p.y) for p in notch], MARK_LINE)
a0, a1 = (math.degrees(math.atan2(p.y, p.x)) for p in (notch[0], notch[-1]))
fl.arc(CT, 0, CTR, a0, a1 + 360, MARK_LINE, 64)
fl.text("N122", 2.36, 0.62, height=0.9); fl.text("Z844", 2.36, -0.62, height=0.9)
mark(fl, "ce_logo.svg", 6.87, 3.7)
mark(fl, "exclamation_encircled.svg", 12.1, 3.9, stroke=16.0)
x0, x1 = min(p[0] for p in fl.v), max(p[0] for p in fl.v); y0, y1 = min(p[1] for p in fl.v), max(p[1] for p in fl.v)
km = MARKS_W / (x1 - x0)
print("REPORT marks row %.2f x %.2f mm" % (MARKS_W, (y1 - y0) * km))
sheet("Text_RegulatoryMarks", [((x - (x0 + x1) / 2) * km, (y - (y0 + y1) / 2) * km) for x, y in fl.v], fl.f, MARKS_Z)
for f in list(bpy.data.fonts):        # do not keep the font file in the .blend
    if f is FONT: bpy.data.fonts.remove(f)

# ---- port inserts ------------------------------------------------------------------------------------------------
JN = 28
jv, jf, jm = [], [], []
for r in (JACK_R, JACK_BORE):                                     # collar follows the body surface, 0.25 mm in
    for k in range(JN):
        x, dp = JACK_X + r * math.cos(2 * math.pi * k / JN), JACK_Y + r * math.sin(2 * math.pi * k / JN)
        d = edge_inset(dp, lambda d, x=x: (x, -(b - d)))
        jv.append(P(x, dp, -(b - d) + 0.25))
jf += strip(0, JN, JN); jm += [0] * JN
jv += [P(JACK_X + JACK_BORE * math.cos(2 * math.pi * k / JN), JACK_Y + JACK_BORE * math.sin(2 * math.pi * k / JN), -b + 4.0) for k in range(JN)]
jf += strip(JN, 2 * JN, JN); jm += [1] * JN
jf.append(tuple(range(2 * JN, 3 * JN))); jm.append(1)
jack = new_object("HeadphoneJack", jv, jf, [M_JACK, M_DARK], jm)
bm = bmesh.new(); bm.from_mesh(jack.data)
for f in bm.faces:
    c = f.calc_center_median()
    want = Vector((0, 0, -1)) if f.material_index == 0 or len(f.verts) > 4 else Vector((JACK_X - c.x, (-D / 2 + JACK_Y) - c.y, 0))
    if f.normal.dot(want) < 0: f.normal_flip()
    if len(f.verts) == 4 and f.material_index == 1: f.smooth = True
bm.to_mesh(jack.data); bm.free()

tx, ty0, ty1, tz0, tz1 = 9.6, 2.95, 3.65, -b + 1.3, -b + DOCK_POCKET
tv = [P(sx * tx, dp, z) for z in (tz0, tz1) for dp in (ty0, ty1) for sx in (-1, 1)]
tf = [(0, 1, 3, 2), (0, 1, 5, 4), (2, 3, 7, 6), (0, 2, 6, 4), (1, 3, 7, 5)]
new_object("DockConnector", tv, tf, [M_TONGUE])
dock = bpy.data.objects["DockConnector"]
bm = bmesh.new(); bm.from_mesh(dock.data)
mid = Vector((0, -D / 2 + (ty0 + ty1) / 2, tz1))
for f in bm.faces:
    if f.normal.dot(f.calc_center_median() - mid) < 0: f.normal_flip()
bm.to_mesh(dock.data); bm.free()

# ---- scale to app units, origins at part centres, root -----------------------------------------------------------
S = Matrix.Diagonal((1 / MM_PER_UNIT,) * 3 + (1,))
parts = [o for o in col.objects if o.type == 'MESH']
for o in parts + [clean]:
    o.data.transform(S)
    if o is clean: continue
    cs = [v.co for v in o.data.vertices]
    c = (Vector([min(p[i] for p in cs) for i in range(3)]) + Vector([max(p[i] for p in cs) for i in range(3)])) / 2
    o.data.transform(Matrix.Translation(-c)); o.location = c
    o.data.update()
bpy.context.view_layer.update()

# Body normals: the port cuts leave long thin faces on a mirror surface, so take the outer surface's normals from
# the uncut mesh (nearest point, interpolated); cut walls and the hidden floor stay flat.
cm = clean.data
src = [p for p in cm.polygons if p.material_index != DARK]
tree = BVHTree.FromPolygons([v.co.copy() for v in cm.vertices], [tuple(p.vertices) for p in src])
cn = [c.vector.copy() for c in cm.corner_normals]
bd = body.data; off = body.location
normals = []
for p in bd.polygons:
    for li in p.loop_indices:
        if p.material_index == DARK:
            normals.append(tuple(p.normal)); continue
        co = bd.vertices[bd.loops[li].vertex_index].co + off
        if (co.y * MM_PER_UNIT + D / 2) > YW + 0.02:          # on the back: exact normal of the shape function
            normals.append(tuple(back_normal(co.x * MM_PER_UNIT, co.z * MM_PER_UNIT))); continue
        loc, _, idx, _ = tree.find_nearest(co)
        sp = src[idx]
        w = poly_3d_calc([cm.vertices[v].co for v in sp.vertices], loc)
        n = Vector((0, 0, 0))
        for wi, lj in zip(w, sp.loop_indices): n += cn[lj] * wi
        normals.append(tuple(n.normalized()))
bd.polygons.foreach_set("use_smooth", [True] * len(bd.polygons))
bd.normals_split_custom_set(normals)
bpy.data.meshes.remove(cm)            # also drops the unlinked `clean` object
body.data.name = "Body"              # USD names the prim after the mesh data
for name in ["AntennaWindow"] + SHEETS:                          # thin sheets lying on the back: same exact normals
    o = bpy.data.objects[name]; me = o.data
    me.polygons.foreach_set("use_smooth", [True] * len(me.polygons))
    me.normals_split_custom_set([tuple(back_normal((me.vertices[l.vertex_index].co.x + o.location.x) * MM_PER_UNIT,
                                                   (me.vertices[l.vertex_index].co.z + o.location.z) * MM_PER_UNIT))
                                 for l in me.loops])

root = bpy.data.objects.new("iPodTouch2G_Root", None); col.objects.link(root)
for o in parts:
    o.parent = root
for blk in [m for m in bpy.data.meshes if m.users == 0]:
    bpy.data.meshes.remove(blk)

# ---- report ------------------------------------------------------------------------------------------------------
bpy.context.view_layer.update()
def wbox(objs):
    pts = [o.matrix_world @ v.co for o in objs for v in o.data.vertices]
    return Vector([min(p[i] for p in pts) for i in range(3)]), Vector([max(p[i] for p in pts) for i in range(3)])
lo, hi = wbox([body])
print("REPORT body mm (W, D, H):", [round((hi[i] - lo[i]) * MM_PER_UNIT, 3) for i in range(3)],
      "centre", [round((hi[i] + lo[i]) / 2 * MM_PER_UNIT, 3) for i in range(3)])
for o in sorted(parts, key=lambda o: o.name):
    l, h = wbox([o]); o.data.calc_loop_triangles()
    print("REPORT %-18s size mm %-24s centre mm %-26s tris %d" % (o.name, [round((h[i] - l[i]) * MM_PER_UNIT, 2) for i in range(3)],
          [round((h[i] + l[i]) / 2 * MM_PER_UNIT, 2) for i in range(3)], len(o.data.loop_triangles)))
print("REPORT total tris", sum(len(o.data.loop_triangles) for o in parts))

bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, NAME + ".blend"), compress=True)
bpy.ops.object.select_all(action='DESELECT')
for o in col.objects:
    o.select_set(o.type in ('MESH', 'EMPTY'))
bpy.ops.wm.usd_export(filepath=os.path.join(HERE, NAME + ".usdz"), selected_objects_only=True,
                      export_materials=True, generate_preview_surface=True, export_textures_mode='NEW',
                      overwrite_textures=True, triangulate_meshes=True, convert_orientation=False,
                      export_animation=False, export_lights=False, export_cameras=False, root_prim_path="/root")
