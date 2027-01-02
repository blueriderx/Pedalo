"""Models the pedals, amps and cabinets in Blender and renders the pictures that the app shows.

    python assets/gear/make_gear.py "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" [name ...]

Needs Blender 5.3 and Pillow. Writes <name>.webp next to this file, and gear.json: where the controls are on each picture.
Everything here is modelled from scratch: no photographs, no makers' names or logos.

Lengths are in the points of a card at 100 %, x to the right and y down; z is the height towards the viewer.
"""
import json, math, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCALE = 2           # pixels per point: sharp at 200 %
FRAMES, COLUMNS = 32, 8   # a knob's turn; the app rotates the nearest frame by what is left
SWEEP = 144         # degrees to either side, as JUCE's rotary sliders

WHITE, DARK = (.87, .88, .84), (.018, .014, .010)

def srgb(h):
    c = [((h >> s) & 255) / 255 for s in (16, 8, 0)]
    return tuple(v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4 for v in c)

# ---------------------------------------------------------------------------------------------------------- What there is
def row(ids, w, y=86, inset=12):
    n = len(ids); step = (w - 2 * inset - 8) / n
    return {i: (w / 2 + step * (k - (n - 1) / 2), y) for k, i in enumerate(ids)}
def square(ids, w):
    return {i: (w / 2 + (-46 if k % 2 == 0 else 46), 76 + 86 * (k // 2)) for k, i in enumerate(ids)}

def grid(ids, w):
    return {i: (w / 2 + 74 * (k % 3 - 1), 76 + 86 * (k // 3)) for k, i in enumerate(ids)}

def pedal(w, body, ink, knobs, big, small, motif, knob, r=23, big_y=182, size=30, finish='enamel', **more):
    g = dict(kind='pedal', w=w, h=372, body=body, ink=ink, knobs=knobs, r=r, knob=knob, big=big, small=small, motif=motif, size=size, big_y=big_y,
             finish=finish, lamp=(w / 2, 276, 6), switch=(w / 2, 319, 25), text=(22, 246, w - 44, 16), labels={}, toggles={})
    g.update(more); return g

def compact(w, body, ink, knobs, big, small, knob, plate=232, **more):
    """A small one with its whole lower half as the switch: a plate with a rubber pad on it. Its lamp is at the top."""
    top = plate + (52 if plate < 200 else 40)
    return pedal(w, body, ink, knobs, big, small, 'none', knob, **{**dict(r=21, plate=plate, pad=top, lamp=(w / 2, 22, 5), switch=(w / 2, (top + 336) / 2, 42), text=(22, plate - 21, w - 44, 16)), **more})

def amp(body, finish, panel, ink, knob, cloth, name, script, top=False, front='cloth', logo='plate', pipe=(.75, .70, .58), corners=True, **more):
    """A head: wide and low, on rubber feet. top: the panel is above the cloth or below it. front: cloth, vinyl or mesh."""
    ids = ['gain', 'bass', 'mid', 'treble', 'presence', 'master', 'level']
    y = 86 if top else 196
    g = dict(kind='amp', w=560, h=270, body=body, finish=finish, panel=panel, ink=ink, knob=knob, r=17, cloth=cloth, big=name, script=script, top=top, front=front, logo=logo, pipe=pipe, corners=corners,
             knobs={i: (62 + 59 * k, y) for k, i in enumerate(ids)}, labels={}, toggles={},
             lamp=(474, y, 8), switch=(514, y, 17), text=(150, 222 if top else 118, 260, 16), badge=(150, 164, 260, 58) if top else (150, 60, 260, 58))
    g.update(more); return g

def cabinet(body, finish, cloth, rows, per_row, part, name, **more):
    return dict(kind='cabinet', w=340, h=372, body=body, finish=finish, panel=0xff6a6f75, ink=WHITE, knob='fluted-black', r=17, cloth=cloth, big=name,
                rows=rows, per_row=per_row, part=part, knobs={i: (52 + 64 * k, 316) for k, i in enumerate(['mic', 'lowCut', 'highCut', 'level'])}, labels={}, toggles={},
                lamp=(302, 291, 6), switch=(302, 324, 15), text=(24, 238, 292, 16), badge=(80, 15, 180, 28), grille=(20, 54, 300, 206), **more)

GEAR = {
    'compressor': pedal(204, 0x9c2422, WHITE, row(['sustain', 'level'], 204), 'Comp', 'OTA COMPRESSOR', 'none', 'fluted-black', script=True, size=52, big_y=196),
    'wah': pedal(232, 0x222427, WHITE, row(['position', 'auto', 'level'], 232), 'WAH', 'INDUCTOR', 'tread', 'capped-silver', finish='crinkle',
                 lamp=(116, 151, 6), switch=(116, 262, 88), text=(30, 334, 172, 16)),
    'fuzz': pedal(280, 0x2a6ba3, WHITE, {'fuzz': (88, 96), 'level': (192, 96)}, 'FUZZ', '', 'rings', 'fluted-black', h=284, size=36, round=True, # two eyes, a nose and a smile
                  lamp=(140, 52, 6), switch=(140, 160, 23), text=(60, 190, 160, 16)),
    'overdrive': pedal(232, 0x2b7a42, WHITE, row(['drive', 'tone', 'level'], 232), '808', 'OVERDRIVE', 'none', 'fluted-black', size=50, big_y=186, button=(76, 262, 80, 80), switch=(116, 302, 40), lamp=(116, 242, 5), text=(22, 346, 188, 14)),
    'distortion': pedal(232, 0x141416, WHITE, row(['distortion', 'filter', 'level'], 232), 'OP-AMP', 'DISTORTION', 'frame', 'skirted-black', size=34, big_y=192, finish='crinkle'),
    'sustainer': pedal(252, 0xc3c7ca, DARK, row(['sustain', 'tone', 'level'], 252), 'SUSTAIN', 'FOUR TRANSISTOR FUZZ', 'pinstripe', 'fluted-black', r=27, size=38, big_y=190, finish='brushed', big_ink=0xb3261e),
    'phaser': pedal(212, 0xf79a45, DARK, row(['rate', 'depth'], 212), 'Phase', 'FOUR STAGE', 'none', 'fluted-black', script=True, size=54, big_y=196, toggles={'feedback': (168, 319)}, switch=(88, 319, 25), lamp=(88, 276, 6)),
    'chorus': compact(232, 0x6fb4dc, DARK, row(['rate', 'depth', 'mix'], 232, 90), 'CHORUS', 'BUCKET BRIGADE', 'capped-silver', plate=172, size=26),
    'tremolo': pedal(236, 0xe0cd9c, DARK, row(['rate', 'depth', 'shape'], 236), 'Tremolo', 'VOLUME MODULATION', 'pulse', 'pointer-brown', script=True, size=36, toggles={'stereo': (200, 319)}, switch=(112, 319, 25), lamp=(112, 276, 6)),
    'gate': pedal(204, 0x47555c, WHITE, row(['threshold', 'release'], 204), 'GATE', '', 'none', 'fluted-black', big_y=150, size=22,
                  screen=(28, 168, 148, 42), badge=(28, 216, 148, 30), badge_kind='button', lamp=(102, 275, 6), text=(28, 168, 148, 16)),
    'noiseReducer': pedal(232, 0x2f6f73, WHITE, row(['reduction', 'sensitivity', 'release'], 232), 'QUIET', 'FOUR BAND NOISE REDUCER', 'none', 'fluted-white', size=44, big_y=188),
    'eq': pedal(372, 0x4c4372, WHITE, row(['bass', 'mid', 'midFreq', 'treble', 'presence', 'level'], 372, 194), 'EQUALIZER', '', 'none', 'fluted-white', r=21, big_y=256, size=20, finish='brushed',
                grille=(28, 34, 316, 112), lamp=(186, 283, 6), switch=(186, 323, 25)),
    'nam': pedal(300, 0x33373d, WHITE, {'input': (70, 198), 'output': (150, 198)}, 'NAM', '', 'none', 'skirted-black', big_y=258, size=22, finish='brushed',
                 badge=(48, 16, 174, 28), badge_kind='screen', screen=(28, 58, 244, 82), toggles={'normalise': (234, 204)}, lamp=(150, 284, 6), switch=(150, 324, 25), text=(28, 58, 244, 16)),
    'delay': compact(212, 0xa8325f, WHITE, square(['time', 'note', 'repeat', 'mix'], 212), 'DELAY', 'ANALOG', 'capped-silver', size=18),
    'reverb': pedal(212, 0x17595d, WHITE, square(['preDelay', 'decay', 'tone', 'mix'], 212), 'REVERB', 'PLATE', 'none', 'capped-silver', r=21, big_y=226, size=24, finish='brushed', lamp=(106, 280, 6), text=(22, 251, 168, 16)),
    'studioCompressor': pedal(256, 0x2f5d8c, WHITE, grid(['threshold', 'ratio', 'attack', 'release', 'blend', 'level'], 256), 'COMP', 'STUDIO', 'none', 'capped-silver', r=21, big_y=226, size=24, finish='brushed', lamp=(128, 280, 6), text=(22, 251, 212, 16)),
    'highGain': pedal(256, 0x4a1012, WHITE, grid(['gain', 'tight', 'level', 'bass', 'mid', 'treble'], 256), 'HIGH GAIN', 'THREE STAGES', 'none', 'fluted-silver', r=21, big_y=226, size=24, finish='crinkle', lamp=(128, 280, 6), text=(22, 251, 212, 16)),
    'flanger': compact(212, 0x5f45a0, WHITE, square(['rate', 'depth', 'manual', 'feedback'], 212), 'FLANGER', 'BUCKET BRIGADE', 'capped-silver', size=18),
    'digitalDelay': compact(256, 0xdfe4e8, DARK, grid(['time', 'note', 'repeat', 'tone', 'mix'], 256), 'DELAY', 'DIGITAL', 'capped-silver', size=18, big_ink=0x1d4fa0, toggles={'pingPong': (202, 166)}),
    'trebleBoost': pedal(232, 0x8d9194, DARK, {'boost': (74, 90), 'level': (158, 90)}, 'TREBLE', 'GERMANIUM BOOSTER', 'pinstripe', 'skirted-black', r=27, size=34, big_y=190, finish='crinkle'),
    'transparentDrive': pedal(212, 0x3f5f98, WHITE, square(['gain', 'bass', 'treble', 'level'], 212), 'Clear', 'TRANSPARENT DRIVE', 'none', 'fluted-black', script=True, r=21, big_y=226, size=30, lamp=(106, 280, 6), text=(22, 251, 168, 16)),
    'goldDrive': pedal(280, 0xd6a548, DARK, row(['gain', 'treble', 'level'], 280), 'Blend', 'CLEAN + GERMANIUM', 'none', 'pointer-brown', script=True, r=27, size=54, big_y=192, big_ink=0x5a1410),
    'bluesDrive': compact(232, 0x1f57b0, WHITE, row(['gain', 'tone', 'level'], 232, 90), 'BLUES', 'TWO STAGE DRIVE', 'capped-silver', plate=172, size=26),
    'orangeDistortion': compact(232, 0xff8c34, DARK, row(['distortion', 'tone', 'level'], 232, 90), 'DISTORTION', 'TRANSISTOR AND OP-AMP', 'fluted-black', plate=172, size=21),
    'opAmpFuzz': pedal(252, 0xc9ccce, DARK, row(['sustain', 'tone', 'level'], 252), 'FUZZ', 'OP-AMP SUSTAINER', 'frame', 'skirted-black', r=27, size=36, big_y=192, finish='brushed', big_ink=0x1d3f94),
    'cleanBoost': pedal(232, 0xe9e4d4, DARK, row(['level', 'bass', 'treble'], 232), 'Boost', 'CLEAN', 'none', 'fluted-black', script=True, size=52, big_y=192, big_ink=0xa8231c),
    'graphicEq': pedal(372, 0x59616a, WHITE, {i: (186 + 84 * (k % 4 - 1.5), 76 + 86 * (k // 4)) for k, i in enumerate(['b100', 'b200', 'b400', 'b800', 'b1600', 'b3200', 'b6400', 'level'])}, 'GRAPHIC EQ', 'SEVEN BANDS', 'none', 'fluted-white', r=21, big_y=226, size=24, finish='brushed', lamp=(186, 280, 6), text=(22, 251, 328, 16)),
    'acoustic': pedal(232, 0x7d4a22, WHITE, row(['body', 'top', 'level'], 232), 'Acoustic', 'BODY SIMULATOR', 'none', 'skirted-cream', script=True, size=40, big_y=192, big_ink=0xf0d9a8),
    'vibrato': pedal(212, 0x17202c, WHITE, row(['rate', 'depth'], 212), 'Vibrato', 'PITCH MODULATION', 'pulse', 'pointer-black', script=True, size=40, big_y=182, big_ink=0x7fd0e8),
    'octaver': pedal(232, 0x3b2f74, WHITE, row(['dry', 'sub', 'up'], 232), 'OCTAVE', 'POLYPHONIC', 'pinstripe', 'fluted-silver', size=34, big_y=190),
    'pitch': pedal(232, 0xa9161e, WHITE, row(['position', 'interval', 'mix'], 232), 'PITCH', 'TWO OCTAVES', 'tread', 'fluted-black', lamp=(116, 151, 6), switch=(116, 262, 88), text=(30, 334, 172, 16)),
    'volume': pedal(232, 0x6d747c, WHITE, row(['position', 'minimum'], 232), 'VOLUME', 'AUDIO TAPER', 'tread', 'fluted-black', finish='brushed', lamp=(116, 151, 6), switch=(116, 262, 88), text=(30, 334, 172, 16)),
    # In the order of AmpBlock's and CabinetBlock's models
    'amp-0': amp(0x17191b, 'tolex', 0x0d0f11, WHITE, 'skirted-black', 0xb4bcc2, 'US Clean', True, top=True, logo='raised', pipe=(.80, .81, .83)),
    'amp-1': amp(0xc79a4c, 'tweed', 0xd6dadd, DARK, 'pointer-black', 0x5d3a22, 'Tweed Crunch', True, top=True, pipe=(.12, .06, .03), corners=False),
    'amp-2': amp(0x161718, 'tolex', 0xe9c877, DARK, 'capped-gold', 0, 'British Lead', True, front='vinyl', logo='raised', pipe=(.86, .84, .78), wide=True),
    'amp-3': amp(0x17191b, 'tolex', 0xe6eaed, srgb(0x08204a), 'skirted-black', 0x8fa9ba, 'US Deluxe', True, top=True, logo='raised', pipe=(.80, .81, .83)),
    'amp-4': amp(0x6e1a20, 'tolex', 0xf6dc96, DARK, 'capped-gold', 0, 'British Plexi', True, front='vinyl', logo='raised', pipe=(.90, .88, .80), corners=False),
    'amp-5': amp(0x1b1c1e, 'crinkle', 0x8a3a28, WHITE, 'pointer-black', 0x6a3a22, 'British Chime', True, top=True, pipe=(.80, .55, .20), diamonds=(0xd0a064, 17, 2.2), corners=False),
    'amp-6': amp(0x3c2554, 'tolex', 0x141417, WHITE, 'capped-silver', 0x08080a, 'Modern Lead', False, front='mesh', logo='raised', pipe=(.03, .03, .035), diamonds=(0x6a6e75, 9, 2.0)),
    'ir': {**cabinet(0x2a3034, 'crinkle', 0x4f5c60, 1, 1, 1, ''), 'knobs': {'lowCut': (52, 316), 'highCut': (116, 316), 'level': (180, 316)}, 'toggles': {'normalise': (246, 322)}},
    'cabinet-0': cabinet(0x191b1d, 'tolex', 0xb9c3cb, 1, 2, 1, '2x12 Open US'),
    'cabinet-1': cabinet(0x1b1c1e, 'crinkle', 0x7a4a2c, 1, 2, 1, '2x12 Open UK', pipe=(.80, .55, .20), diamonds=(0xd0a064, 19, 1.8), corners=False),
    'cabinet-2': cabinet(0x161718, 'tolex', 0x6b4e33, 2, 2, 1, '4x12 Closed Vintage', pipe=(.80, .55, .20), corner='black'),
    'cabinet-3': cabinet(0x141517, 'tolex', 0x34383c, 2, 2, 1, '4x12 Closed Modern', pipe=(.30, .31, .33), corner='black'),
    'cabinet-4': cabinet(0xc79a4c, 'tweed', 0x9b6a3c, 1, 1, .9, '1x12 IR'),
    'cabinet-5': cabinet(0x50351f, 'tolex', 0xc9ab78, 1, 1, 1, '1x15 IR'),
    'cabinet-6': cabinet(0xd9ccab, 'tolex', 0x8a3a34, 1, 2, .84, '2x10 IR'),
    'cabinet-7': cabinet(0x20323f, 'tolex', 0xc4c9cc, 2, 2, 1, '4x12 IR'),
    'cabinet-8': cabinet(0x141416, 'crinkle', 0x2a2d31, 2, 2, 1, 'US Modern IR', pipe=(.46, .47, .49), diamonds=(0x8a8f96, 24, 2.2), bars=True),
}
KNOBS = ['fluted-black', 'fluted-silver', 'fluted-white', 'capped-silver', 'capped-gold', 'pointer-black', 'pointer-brown', 'skirted-cream', 'skirted-black']
KNOB_FRAME = 160    # pixels; the knob's radius is a third of it, which leaves room for the shadow
LABELS = {'preDelay': 'PRE-DELAY', 'mic': 'MIC EDGE', 'lowCut': 'LOW CUT', 'highCut': 'HIGH CUT', 'midFreq': 'MID FREQ', 'normalise': 'NORMALIZE', 'pingPong': 'PING-PONG',
          'b100': '100', 'b200': '200', 'b400': '400', 'b800': '800', 'b1600': '1.6K', 'b3200': '3.2K', 'b6400': '6.4K'}

# -------------------------------------------------------------------------------------------------------------- In Blender
def render(folder, names):
    import bpy
    from mathutils import Vector
    U = 1 / 30      # Blender units per point
    font_dir = 'C:/Windows/Fonts/'
    BOLD, HEAVY, SCRIPT = 'arialbd.ttf', 'ariblk.ttf', 'BRUSHSCI.TTF' if os.path.exists(font_dir + 'BRUSHSCI.TTF') else 'segoescb.ttf'

    def begin():
        bpy.ops.wm.read_factory_settings(use_empty=True)
        s = bpy.context.scene
        w = bpy.data.worlds.new('w'); s.world = w; w.use_nodes = True
        n, l = w.node_tree.nodes, w.node_tree.links
        bg = next(x for x in n if x.type == 'BACKGROUND')
        # A dim room with a large lamp behind the viewer's head and a window to the left, for the metal to mirror
        tc = n.new('ShaderNodeTexCoord'); total = None
        for direction, width, power in (((-.35, .85, .55), .86, 2.4), ((-.95, .1, .35), .90, 1.3), ((.8, -.5, .4), .90, .5)):
            dot = n.new('ShaderNodeVectorMath'); dot.operation = 'DOT_PRODUCT'; dot.inputs[1].default_value = Vector(direction).normalized()
            l.new(tc.outputs['Generated'], dot.inputs[0])
            m = n.new('ShaderNodeMapRange'); m.interpolation_type = 'SMOOTHSTEP'
            m.inputs['From Min'].default_value = width; m.inputs['From Max'].default_value = min(.999, width + .12); m.inputs['To Max'].default_value = power
            l.new(dot.outputs['Value'], m.inputs['Value'])
            if total is None: total = m.outputs[0]
            else:
                a = n.new('ShaderNodeMath'); l.new(total, a.inputs[0]); l.new(m.outputs[0], a.inputs[1]); total = a.outputs[0]
        a = n.new('ShaderNodeMath'); a.inputs[1].default_value = .11; l.new(total, a.inputs[0])
        l.new(a.outputs[0], bg.inputs['Strength']); bg.inputs['Color'].default_value = (.96, .98, 1, 1)
        for direction, power, angle, colour in (((-.35, 1.0, 1.35), 2.1, 9, (1, .97, .93)), ((.9, .2, 1.1), .3, 30, (.86, .93, 1))):
            d = bpy.data.lights.new('sun', 'SUN'); d.energy = power; d.angle = math.radians(angle); d.color = colour
            o = bpy.data.objects.new('sun', d); o.rotation_euler = Vector(direction).to_track_quat('Z', 'Y').to_euler(); s.collection.objects.link(o)
        return s

    def material(name, colour, metal=0, rough=.4, coat=0, finish=None, alpha=None, weave=.5):
        m = bpy.data.materials.new(name); m.use_nodes = True
        n, l = m.node_tree.nodes, m.node_tree.links
        b = next(x for x in n if x.type == 'BSDF_PRINCIPLED')
        for k, v in {'Base Color': (*colour, 1), 'Metallic': metal, 'Roughness': rough, 'Coat Weight': coat, 'Coat Roughness': .15}.items(): b.inputs[k].default_value = v
        def coords(scale):
            tc = n.new('ShaderNodeTexCoord'); mp = n.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = scale
            l.new(tc.outputs['Object'], mp.inputs[0]); return mp.outputs[0]
        def noise(scale, detail=2):
            t = n.new('ShaderNodeTexNoise'); t.inputs['Scale'].default_value = 1; t.inputs['Detail'].default_value = detail; l.new(coords(scale), t.inputs['Vector']); return t.outputs[0]
        def bump(height, strength, distance=.03):
            u = n.new('ShaderNodeBump'); u.inputs['Strength'].default_value = strength; u.inputs['Distance'].default_value = distance
            l.new(height, u.inputs['Height']); l.new(u.outputs[0], b.inputs['Normal'])
        def shades(height, low, high, a=.35, z=.65):
            r = n.new('ShaderNodeValToRGB'); e = r.color_ramp.elements
            e[0].position, e[1].position = a, z
            e[0].color, e[1].color = (*[c * low for c in colour], 1), (*[min(1, c * high) for c in colour], 1)
            l.new(height, r.inputs[0]); l.new(r.outputs[0], b.inputs['Base Color'])
        if finish == 'enamel':
            h = noise((26, 26, 26)); bump(h, .10); shades(h, .84, 1.16)
        elif finish == 'crinkle':
            h = noise((17, 17, 17), 4); bump(h, .55); shades(h, .7, 1.4)
        elif finish == 'brushed':
            h = noise((.5, 42, 6), 3); bump(h, .12); shades(h, .80, 1.18)
        elif finish == 'tolex':
            t = n.new('ShaderNodeTexVoronoi'); t.feature = 'SMOOTH_F1'; t.inputs['Scale'].default_value = 1; l.new(coords((9, 9, 9)), t.inputs['Vector'])
            bump(t.outputs['Distance'], .75, .05); shades(t.outputs['Distance'], 1.25, .75, .1, .7)
        elif finish == 'tweed':
            t = n.new('ShaderNodeTexWave'); t.bands_direction = 'DIAGONAL'; t.inputs['Scale'].default_value = 1; t.inputs['Distortion'].default_value = .6; t.inputs['Detail Scale'].default_value = 4
            l.new(coords((5.4, 5.4, 0)), t.inputs['Vector']); bump(t.outputs[1], .35); shades(t.outputs[1], .52, 1.22, .2, .8)
        elif finish == 'cloth':
            # Threads both ways, with holes between them
            waves = []
            for axis in ('X', 'Y'):
                t = n.new('ShaderNodeTexWave'); t.bands_direction = axis; t.inputs['Scale'].default_value = 1; l.new(coords((3.1, 3.1, 0)), t.inputs['Vector']); waves.append(t.outputs[1])
            top = n.new('ShaderNodeMath'); top.operation = 'MAXIMUM'; l.new(waves[0], top.inputs[0]); l.new(waves[1], top.inputs[1])
            bump(top.outputs[0], .5); shades(top.outputs[0], .45, 1.15, .4, .95)
            r = n.new('ShaderNodeMapRange'); r.inputs['From Min'].default_value = .30; r.inputs['From Max'].default_value = .85; r.inputs['To Min'].default_value = alpha; r.inputs['To Max'].default_value = min(1, alpha + weave)
            l.new(top.outputs[0], r.inputs['Value']); l.new(r.outputs[0], b.inputs['Alpha'])
        return m

    M = {}
    def common():
        M.clear()
        M.update(chrome=material('chrome', (.80, .81, .83), 1, .13), steel=material('steel', (.46, .47, .49), 1, .32, finish='brushed'), hole=material('hole', (.008, .008, .009), 0, .7),
                 rubber=material('rubber', (.016, .016, .017), 0, .62), glass=material('glass', (.055, .012, .010), 0, .08, 1), gold=material('gold', (.86, .62, .27), .55, .34), label=material('label', (.72, .73, .75), .6, .34, finish='brushed'))

    def finish_object(o, m, bevel=0, segments=4, angle=35):
        o.data.materials.append(m)
        for p in o.data.polygons: p.use_smooth = True
        if bevel:
            b = o.modifiers.new('b', 'BEVEL'); b.width = bevel * U; b.segments = segments; b.limit_method = 'ANGLE'; b.angle_limit = math.radians(angle)
        o.modifiers.new('n', 'WEIGHTED_NORMAL'); return o

    class Table:
        """Puts things at card coordinates."""
        def __init__(self, w, h): self.w, self.h = w, h
        def at(self, x, y, z=0): return ((x - self.w / 2) * U, (self.h / 2 - y) * U, z * U)
        def disc(self, x, y, z, r, h, m, bevel=0, n=72, top=None, spin=0, side=False):
            bpy.ops.mesh.primitive_cone_add(vertices=n, radius1=r * U, radius2=(r if top is None else top) * U, depth=h * U, location=self.at(x, y, z + (0 if side else h / 2)), rotation=(0, math.pi / 2, 0) if side else (0, 0, spin))
            return finish_object(bpy.context.object, m, bevel)
        def dome(self, x, y, z, r, h, m):
            bpy.ops.mesh.primitive_uv_sphere_add(segments=72, ring_count=36, radius=1, location=self.at(x, y, z)); o = bpy.context.object
            o.scale = (r * U, r * U, h * U); bpy.ops.object.transform_apply(location=False, rotation=False, scale=True); return finish_object(o, m)
        def slab(self, x, y, w, h, z, depth, m, corner=0, edge=0, spin=0):
            """x, y, w, h as a rectangle; its top is at z + depth."""
            pts = []; corner = min(corner, w / 2, h / 2)
            for cx, cy, a0 in ((w / 2 - corner, h / 2 - corner, 0), (-w / 2 + corner, h / 2 - corner, 90), (-w / 2 + corner, -h / 2 + corner, 180), (w / 2 - corner, -h / 2 + corner, 270)):
                for i in range(13 if corner else 1):
                    a = math.radians(a0 + 90 * i / 12); pts.append(((cx + corner * math.cos(a)) * U, (cy + corner * math.sin(a)) * U))
            n = len(pts); me = bpy.data.meshes.new('slab')
            me.from_pydata([(*p, 0) for p in pts] + [(*p, depth * U) for p in pts], [], [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)])
            o = bpy.data.objects.new('slab', me); bpy.context.collection.objects.link(o); o.location = self.at(x + w / 2, y + h / 2, z); o.rotation_euler = (0, 0, spin)
            return finish_object(o, m, edge, 5, 50)
        def text(self, s, x, y, size, m, z, font=BOLD, space=1.05, raised=.12, align='CENTER'):
            c = bpy.data.curves.new('t', 'FONT'); c.body = s; c.font = bpy.data.fonts.load(font_dir + font, check_existing=True)
            c.size = size * U * 1.33; c.align_x = align; c.align_y = 'CENTER'; c.extrude = raised * U; c.space_character = space; c.materials.append(m)
            o = bpy.data.objects.new('t', c); o.location = self.at(x, y, z); bpy.context.collection.objects.link(o); return o
        def ribbon(self, points, width, m, z):
            """A printed line."""
            v, f = [], []
            for i, (x, y) in enumerate(points):
                a, b = points[max(0, i - 1)], points[min(len(points) - 1, i + 1)]; dx, dy = b[0] - a[0], b[1] - a[1]; d = math.hypot(dx, dy) or 1
                for side in (-1, 1): v.append(self.at(x - side * dy / d * width / 2, y + side * dx / d * width / 2, z))
                if i: f.append((2 * i - 2, 2 * i - 1, 2 * i + 1, 2 * i))
            me = bpy.data.meshes.new('r'); me.from_pydata(v, [], f); me.materials.append(m); bpy.context.collection.objects.link(bpy.data.objects.new('r', me))
        def screw(self, x, y, z, spin, r=5.5):
            self.disc(x, y, z, r, 2.4, M['steel'], 1.2, 40)
            for k in (0, 1): self.slab(x - r * .62, y - .8, r * 1.24, 1.6, z + 2.0, .5, M['hole'], 0, 0, spin + k * math.pi / 2)

    def ticks(t, x, y, r, m, z):
        for i in range(11):
            a = math.radians(-SWEEP + 2 * SWEEP * i / 10); q = 4.4 if i % 5 == 0 else 3
            t.ribbon([(x + math.sin(a) * d, y - math.cos(a) * d) for d in (r * 1.19, r * 1.19 + q)], 1.5, m, z)

    def switch(t, x, y, z):
        t.disc(x, y, z, 25, 1.8, M['steel'], .8); t.disc(x, y, z + 1.8, 21, 7, M['chrome'], 1.4, 6, spin=.25)
        t.disc(x, y, z + 8.8, 15.5, 7, M['steel'], .8); t.disc(x, y, z + 15, 13.5, 14, M['chrome'], 2); t.dome(x, y, z + 28, 13, 7, M['chrome'])

    def button(t, x, y, w, h, z):
        """A square switch in a sunken frame."""
        t.slab(x - 5, y - 5, w + 10, h + 10, z, 2, M['hole'], 7, .8); t.slab(x, y, w, h, z + 1, 12, M['steel'], 5, 3)
        for i in range(7): t.slab(x + 12, y + 15 + 8 * i, w - 24, 2.2, z + 12.6, 1.2, M['chrome'], 1, .4)

    def treadle(t, g, paint, ink, z):
        """The plate to step on, its name, the rubber pad and the screw that holds the battery in."""
        w, top, pad = g['w'], g['plate'], g['pad']
        t.slab(13, top - 3, w - 26, 359 - top, z - 1, 2.4, M['hole'], 9); t.slab(15, top, w - 30, 353 - top, z, 9, paint, 9, 3.5)
        size = g['size']; y = top + 8 + size * .5
        t.text(g['big'], w / 2, y, size, ink, z + 9, HEAVY, 1.05); t.text(g['small'], w / 2, y + size * .5 + 7, 7, material('ink2', g['ink'], 0, .5), z + 9, BOLD, 1.35)
        t.slab(28, pad, w - 56, 336 - pad, z + 8, 7, M['rubber'], 7, 2.5)
        for i in range(int((336 - pad - 14) / 9)): t.slab(40, pad + 9 + 9 * i, w - 80, 3.6, z + 14.4, 2, M['rubber'], 1.6, .9)
        t.disc(w / 2, 344.5, z + 8, 6, 5, M['rubber'], 1, 32)

    def lamp(t, x, y, z, r):
        bpy.ops.mesh.primitive_torus_add(location=t.at(x, y, z + 1), major_radius=(r + 1.5) * U, minor_radius=2 * U, major_segments=64, minor_segments=20); finish_object(bpy.context.object, M['chrome'])
        t.dome(x, y, z + 1, r, 4.5, M['glass'])

    def motif(t, g, m, z):
        k, w, x = g['motif'], g['w'], g['w'] / 2
        left, right, mid = 30, g['w'] - 30, 228
        wave = lambda period, height, shift=0, env=lambda u: 1, a=left, b=right: [(a + (b - a) * i / 160, mid - height * env(i / 160) * math.sin(2 * math.pi * (b - a) * i / 160 / period + shift)) for i in range(161)]
        if k == 'pulse':
            t.ribbon(wave(7, 10, 0, lambda u: .3 + .7 * math.sin(3 * math.pi * u) ** 2), 1.5, m, z)
        elif k == 'frame': # around the name
            for a, b in (((26, 168), (w - 26, 168)), ((w - 26, 166), (w - 26, 218)), ((w - 26, 216), (26, 216)), ((26, 218), (26, 166))): t.ribbon([a, b], 4, m, z)
        elif k == 'pinstripe':
            for y in (160, 236): t.ribbon([(28, y), (w - 28, y)], 2.4, m, z)
            for y in (164.5, 231.5): t.ribbon([(28, y), (w - 28, y)], 1, m, z)
        elif k == 'rings':
            for r in (126, 121): t.ribbon([(x + r * math.sin(2 * math.pi * i / 180), 141 - r * math.cos(2 * math.pi * i / 180)) for i in range(181)], 1.4, m, z)

    def display(t, x, y, w, h, z):
        t.slab(x - 5, y - 5, w + 10, h + 10, z, 3, M['steel'], 8, 1.4); t.slab(x - 1, y - 1, w + 2, h + 2, z + 2.6, .6, material('screen', (.004, .006, .008), 0, .42), 4)

    def make_pedal(g):
        t, Z = Table(g['w'], g['h']), 78
        w, h, ink = g['w'], g['h'], material('ink', g['ink'], 0, .5)
        big_ink = material('big', srgb(g['big_ink']), 0, .45) if 'big_ink' in g else ink
        metal = {'enamel': .35, 'crinkle': .1, 'brushed': .85}[g['finish']]
        colour = srgb(g['body'])
        paint = material('paint', colour, metal, {'enamel': .36, 'crinkle': .5, 'brushed': .36}[g['finish']], .7 if g['finish'] == 'enamel' else .1, g['finish'])
        if g.get('round'):
            t.disc(w / 2, 141, 0, 135, Z, paint, 12, 180)
        else:
            t.slab(12, 4, w - 24, h - 10, 0, Z, paint, 17, 8)
            for x in (12, w - 12):   # the jacks, where the app draws the cable
                s = -1 if x == 12 else 1
                t.disc(x + s * 2, 24, 40, 11, 5, M['steel'], .8, 6, side=True); t.disc(x + s * 7, 24, 40, 8, 7, M['chrome'], 1, 48, side=True)
            for i, (x, y) in enumerate(((25, 17), (w - 25, 17), (25, h - 19), (w - 25, h - 19))[:0 if 'plate' in g else 2 if g['motif'] == 'tread' else 4]): t.screw(x, y, Z, .5 + 1.3 * i)
        for i, (x, y) in g['knobs'].items():
            ticks(t, x, y, g['r'], ink, Z + .1); t.text(LABELS.get(i, i.upper()), x, y - g['r'] - 14, 8.6, ink, Z)
        if g['motif'] == 'tread':
            t.slab(24, 166, w - 48, 190, Z, 9, M['steel'], 12, 3); t.slab(28, 170, w - 56, 182, Z + 9, 5, M['rubber'], 9, 2)
            for i in range(17): 
                y = 178 + 10 * i
                if not 236 <= y + 3 <= 286 and y < 330: t.slab(38, y, w - 76, 5.4, Z + 13, 5, M['rubber'], 2, 1.6)
            t.slab(58, 238, w - 116, 46, Z + 13, 4, M['label'], 5, 1.2); dark = material('d', DARK, 0, .5)
            t.text(g['big'], w / 2, 256, 21, dark, Z + 17, HEAVY, 1.15); t.text(g['small'], w / 2, 274, 7.5, dark, Z + 17, BOLD, 1.35)
        elif 'plate' in g: treadle(t, g, paint, big_ink, Z)
        elif g.get('round'):
            for k, letter in enumerate(g['big']): # along the lower edge
                a = math.radians(23 * (k - (len(g['big']) - 1) / 2)); o = t.text(letter, w / 2 + 90 * math.sin(a), 141 + 90 * math.cos(a), g['size'], ink, Z, HEAVY); o.rotation_euler = (0, 0, a)
            motif(t, g, ink, Z + .1); switch(t, *g['switch'][:2], Z)
        else:
            t.text(g['big'], w / 2, g['big_y'], g['size'], big_ink, Z, SCRIPT if g.get('script') else HEAVY, 1.0)
            below = 18 if g['r'] < 23 else max(25, g['size'] * .5 + (18 if g['motif'] == 'frame' else 9))
            t.text(g['small'], w / 2, g['big_y'] + below, 7.5 if g['r'] < 23 else 9, ink, Z, BOLD, 1.35)
            motif(t, g, ink, Z + .1)
            if 'button' in g: button(t, *g['button'], Z)
            else: switch(t, *g['switch'][:2], Z)
        for i, (x, y) in g['toggles'].items(): t.text(LABELS.get(i, i.upper()), x, y - 28, 7.2, ink, Z)
        for part, look in ((g.get('screen'), 'screen'), (g.get('grille'), 'screen'), (g.get('badge'), g.get('badge_kind'))):
            if part and look == 'screen': display(t, *part, Z)
            elif part: # a key to press; the app writes on it
                t.slab(part[0] - 3, part[1] - 3, part[2] + 6, part[3] + 6, Z, 1.2, M['hole'], 7); t.slab(*part, Z + 1, 6, M['rubber'], 5, 2)
        lamp(t, *g['lamp'][:2], Z, g['lamp'][2])

    def box(t, g, top, Z, bottom=4):
        """The wooden case of an amp or a cabinet, with metal corners."""
        w, h = g['w'], g['h']
        cover = material('cover', srgb(g['body']), 0, .5, .08, g['finish'])
        t.slab(4, top, w - 8, h - top - bottom, 0, Z, cover, 13, 7)
        for x in (4, w - 4 - 24) if g.get('corners', True) else ():
            for y in (top, h - bottom - 24):
                o = t.slab(x - .8, y - .8, 25.6, 25.6, 1, Z, material('corner', (.055, .055, .06), .3, .3, .2) if g.get('corner') == 'black' else M['chrome'], 12, 6)
                # Only the outer half of it: the rest is under the cover
                cut = t.slab(x + (9 if x < w / 2 else -40), y + (9 if y < h / 2 else -40), 55, 55, -5, Z + 20, M['hole'], 16)
                if bottom > 4 or g.get('corner'): t.screw(x + (6.5 if x < w / 2 else 17.5), y + (6.5 if y < h / 2 else 17.5), Z + 1, x + y, 2.6)
                cut.hide_render = True; b = o.modifiers.new('cut', 'BOOLEAN'); b.object = cut; b.operation = 'DIFFERENCE'
        return cover

    def frame(t, x, y, w, h, z, colour):
        """Piping around the grille."""
        for inset, m, d in ((0, material('pipe', colour, .3, .4), 3), (2.6, M['hole'], 3.2)): t.slab(x + inset, y + inset, w - 2 * inset, h - 2 * inset, z, d, m, 6, .9)

    def diamonds(t, x, y, w, h, z, colour, pitch, width):
        """Threads, or bars, that cross at right angles."""
        m = material('thread', srgb(colour), .1, .6)
        for k in range(1, int((w + h) / pitch) + 1):
            c = k * pitch
            a, b = (min(c, w), c - min(c, w)), (c - min(c, h), min(c, h))
            if abs(a[0] - b[0]) < 2: continue
            t.ribbon([(x + a[0], y + a[1]), (x + b[0], y + b[1])], width, m, z); t.ribbon([(x + w - a[0], y + a[1]), (x + w - b[0], y + b[1])], width, m, z + .05)

    def plate(t, g, x, y, w, h, z):
        panel = material('panel', srgb(g['panel'] & 0xffffff), .8, .36, .1, 'brushed'); ink = material('ink', g['ink'], 0, .5)
        t.slab(x, y, w, h, z, 3, panel, 4, 1)
        for sx in (x + 8, x + w - 8):
            for sy in (y + 8, y + h - 8): t.screw(sx, sy, z + 3, sx * .7 + sy, 3)
        for i, (kx, ky) in g['knobs'].items():
            ticks(t, kx, ky, g['r'], ink, z + 3.1); t.text(LABELS.get(i, i.upper()), kx, ky - g['r'] - 11, 6.9, ink, z + 3, BOLD, 1.0)
        for i, (kx, ky) in g['toggles'].items(): t.text(LABELS.get(i, i.upper()), kx, ky - 28, 6.4, ink, z + 3, BOLD, 1.0)
        lamp(t, *g['lamp'][:2], z + 3, g['lamp'][2])

    def badge(t, g, z, size, script):
        x, y, w, h = g['badge']; m = material('d', DARK, 0, .5)
        t.slab(x, y, w, h, z, 4, M['gold' if script else 'label'], 5, 1.4)
        t.text(g['big'], x + w / 2, y + h / 2, size, m, z + 4, SCRIPT if script else BOLD, 1.0 if script else 1.04)

    def make_amp(g):
        t, Z = Table(g['w'], g['h']), 80
        for x in (44, 84, g['w'] - 118, g['w'] - 78): t.slab(x, 250, 34, 17, 10, 40, M['rubber'], 4, 3)
        cover = box(t, g, 28, Z, 14)
        # A leather strap that bows up between two metal ends
        metal = M['gold' if not g['corners'] else 'chrome']; c = g['w'] / 2
        leather = material('leather', (.16, .07, .03) if g['finish'] == 'tweed' else (.035, .022, .016), 0, .5, .15)
        arc = [(c + 92 * s / 24, 24 - 13 * (1 - (s / 24) ** 4)) for s in range(-24, 25)]
        for k in range(6): t.ribbon(arc, 13 - .35 * k * k, leather, 30 + 2.2 * k)
        for off in (-4.2, 4.2): t.ribbon([(px, py + off) for px, py in arc[3:-3]], .8, material('seam', (.42, .30, .18), 0, .7), 41.5)
        for s in (-1, 1): t.slab(c + s * 96 - 15, 14, 30, 17, 20, 30, metal, 4, 2.5); t.screw(c + s * 96, 22, 50, s, 3)
        x, y, w, h = 26, 146 if g['top'] else 42, g['w'] - 52, 94
        if g.get('wide'): x, w = 18, g['w'] - 36
        frame(t, x - 4, y - 4, w + 8, h + 8, Z - 1, g['pipe'])
        if g['front'] == 'vinyl': t.slab(x, y, w, h, Z + 1, 2, cover, 4, .8)
        else: t.slab(x, y, w, h, Z + 2, 1, material('cloth', srgb(g['cloth']), 0, .8, finish='cloth', alpha=.8) if g['front'] == 'cloth' else material('dark', srgb(g['cloth']), 0, .6), 4)
        if 'diamonds' in g: diamonds(t, x, y, w, h, Z + 3.2, *g['diamonds'])
        if g['logo'] == 'plate': badge(t, g, Z + 3, 22 if g['script'] else 18, g['script'])
        else: # letters of their own, on the front
            bx, by, bw, bh = g['badge']; size = bh * (.72 if g['script'] else .5); font = SCRIPT if g['script'] else HEAVY
            light = g['front'] != 'cloth'
            m = material('letters', (.90, .90, .87) if light else (.012, .012, .014), 0, .3, .3)
            if light: t.text(g['big'], bx + bw / 2 + 1.6, by + bh / 2 + 1.6, size, M['hole'], Z + 3.4, font, 1.0, 1.2)
            t.text(g['big'], bx + bw / 2, by + bh / 2, size, m, Z + (6 if light else 3.6), font, 1.0, 1.2 if light else .4)
        if g.get('wide'): plate(t, g, 14, 148, g['w'] - 28, 96, Z)
        else: plate(t, g, 22, 38 if g['top'] else 148, g['w'] - 44, 96, Z)

    def make_cabinet(g):
        t, Z = Table(g['w'], g['h']), 80
        box(t, g, 4, Z)
        x, y, w, h = g['grille']; frame(t, x - 4, y - 4, w + 8, h + 8, Z - 1, g.get('pipe') or ((.72, .68, .58) if g['finish'] != 'tweed' else (.12, .06, .03)))
        # The speakers stand in front of the cloth, or nothing of them could be seen at this size
        t.slab(x, y, w, h, Z + 2.4, .6, material('cloth', srgb(g['cloth']), 0, .85, finish='cloth', alpha=.9), 4)
        if 'diamonds' in g and not g.get('bars'): diamonds(t, x, y, w, h, Z + 3.2, *g['diamonds'])
        cone, surround, ring = material('cone', (.050, .043, .037), 0, .55, finish='crinkle'), material('surround', (.014, .013, .013), 0, .5), material('ring', (.035, .034, .034), .4, .42)
        cell = min(h / g['rows'], w / g['per_row']); r = (cell - 6) / 2 * g['part']; pitch = min(w / g['per_row'], cell * 1.35)
        for a in range(g['rows']):
            for b in range(g['per_row']):
                cx, cy = x + w / 2 + pitch * (b - (g['per_row'] - 1) / 2), y + h / 2 + cell * (a - (g['rows'] - 1) / 2)
                t.disc(cx, cy, Z + 2, r, 11, ring, 1.6, 96); t.disc(cx, cy, Z + 13, r * .90, .4, surround, 0, 96)
                bpy.ops.mesh.primitive_torus_add(location=t.at(cx, cy, Z + 13), major_radius=r * .84 * U, minor_radius=r * .045 * U, major_segments=96); finish_object(bpy.context.object, surround)
                # The cone goes in; seen from the front it is the inside of a funnel
                n = 96; v, f = [], []
                for q, z in ((.80, 14.6), (.30, 13.6)):
                    v += [(r * q * math.cos(2 * math.pi * i / n) * U, r * q * math.sin(2 * math.pi * i / n) * U, z * U) for i in range(n)]
                f = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
                me = bpy.data.meshes.new('cone'); me.from_pydata(v, [], f); o = bpy.data.objects.new('cone', me); bpy.context.collection.objects.link(o); o.location = t.at(cx, cy, Z); finish_object(o, cone)
                for q in (.44, .54, .64, .74): # ribs pressed into the paper
                    bpy.ops.mesh.primitive_torus_add(location=t.at(cx, cy, Z + 13.7 + .9 * (q - .3) / .5), major_radius=r * q * U, minor_radius=r * .009 * U, major_segments=96); finish_object(bpy.context.object, cone)
                t.dome(cx, cy, Z + 13, r * .33, r * .20, material('cap', (.10, .088, .078), .1, .45))
                for i in range(8):
                    q = 2 * math.pi * (i + .5) / 8; t.disc(cx + r * .95 * math.cos(q), cy + r * .95 * math.sin(q), Z + 13, max(1.3, r * .028), 1, M['steel'], 0, 16)
        if g.get('bars'): diamonds(t, x, y, w, h, Z + 25, *g['diamonds'])
        bx, by, bw, bh = g['badge']; brass = material('brass', (.80, .55, .20), .9, .3)
        t.slab(bx, by, bw, bh, Z, 4, brass, 5, 1.4); t.slab(bx + 1.6, by + 1.6, bw - 3.2, bh - 3.2, Z + 1, 3.4, M['hole'], 4, .5)
        for sx in (bx + 9, bx + bw - 9): t.screw(sx, by + bh / 2, Z + 4, sx, 2.4)
        t.text(g['big'], bx + bw / 2, by + bh / 2, 13.5, material('letters', (.95, .72, .36), 0, .5), Z + 4.6, BOLD, 1.0)
        plate(t, g, 20, 272, g['w'] - 40, 84, Z)

    def make_knob(name, t, x, y, angle):
        """Radius 1/3 of a frame, i.e. 26.7 of its 80 points."""
        shape, colour = name.split('-'); R = KNOB_FRAME / SCALE / 3
        body = {'black': (.013, .013, .014), 'silver': (.013, .013, .014), 'white': (.80, .81, .80), 'gold': (.013, .013, .014), 'brown': (.085, .028, .013), 'cream': (.76, .66, .44)}[colour]
        plastic = material('plastic', body, 0, .32, .3); mark = material('mark', DARK if colour in ('white', 'cream') else (.93, .92, .87), 0, .45)
        s, c = math.sin(angle), math.cos(angle)
        line = lambda a, b, width, z: t.ribbon([(x + s * R * d, y - c * R * d) for d in (a, b)], width, mark, z)
        def fluted(r, z, h, m, count=24, taper=.93):
            n = count * 5; v = []
            for zz, q in ((z, 1), (z + h, taper)):
                for i in range(n):
                    rr = r * q * (1 - .05 * (i % 5 in (0, 1))); a = 2 * math.pi * i / n - angle; v.append((rr * math.cos(a) * U, rr * math.sin(a) * U, zz * U))
            me = bpy.data.meshes.new('f'); me.from_pydata(v, [], [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)] + [tuple(range(n, 2 * n))])
            o = bpy.data.objects.new('f', me); bpy.context.collection.objects.link(o); o.location = t.at(x, y); finish_object(o, m, 1.1, 3)
        if shape == 'fluted':
            t.disc(x, y, 0, R, 4, plastic, 1.2); fluted(R * .95, 3, 34, plastic)
            if colour == 'silver': t.dome(x, y, 36.5, R * .66, 3.4, M['chrome'])
            else: t.dome(x, y, 36, R * .74, 3, plastic)
            line(.22, .90, 3, 41)
        elif shape == 'capped':
            t.disc(x, y, 0, R, 4, plastic, 1.2); fluted(R * .97, 3, 24, plastic, 32)
            lid = material('lid', (.70, .71, .73) if colour == 'silver' else (.80, .55, .20), 1, .22)
            t.disc(x, y, 26, R * .78, 6, lid, 1.6); t.dome(x, y, 31.5, R * .72, 2.6, lid)
            dark = material('m2', DARK, 0, .4); t.ribbon([(x + s * R * d, y - c * R * d) for d in (.18, .74)], 3, dark, 35)
        elif shape == 'skirted':
            t.disc(x, y, 0, R, 9, plastic, 2, top=R * .84); fluted(R * .64, 8, 28, plastic, 20)
            t.dome(x, y, 35.5, R * .50, 2.6, M['chrome'] if colour == 'black' else plastic); line(.66, .97, 3, 12)
        else: # the whole top points
            t.disc(x, y, 0, R * .84, 9, plastic, 2, top=R * .76)
            outline = [(0, 1.02), (.10, .98), (.25, .30), (.31, 0), (.30, -.45), (.22, -.84), (0, -.90), (-.22, -.84), (-.30, -.45), (-.31, 0), (-.25, .30), (-.10, .98)]
            pts = [((px * c + py * s) * R * U, (py * c - px * s) * R * U) for px, py in outline][::-1]; n = len(pts)
            me = bpy.data.meshes.new('p'); me.from_pydata([(*p, 7 * U) for p in pts] + [(*p, 32 * U) for p in pts], [], [tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)])
            o = bpy.data.objects.new('p', me); bpy.context.collection.objects.link(o); o.location = t.at(x, y); finish_object(o, plastic, 3, 4, 25); line(.25, .93, 2.6, 32.3)

    def make_toggle(t, x, y, up):
        t.disc(x, y, 0, 17, 2, M['steel'], .8); t.disc(x, y, 2, 14, 7, M['chrome'], 1.2, 6, spin=.1); t.disc(x, y, 9, 8.5, 5, M['steel'], 1); t.disc(x, y, 13, 6, 1.5, M['hole'], 0)
        d = -1 if up else 1; a, b = Vector(t.at(x, y, 10)), Vector(t.at(x, y + d * 19, 40)); q = (b - a).to_track_quat('Z', 'Y').to_euler()
        bpy.ops.mesh.primitive_cone_add(vertices=48, radius1=3 * U, radius2=5.2 * U, depth=(b - a).length, location=(a + b) / 2, rotation=q); finish_object(bpy.context.object, M['chrome'], .5)
        bpy.ops.mesh.primitive_uv_sphere_add(radius=5.4 * U, location=b, segments=40, ring_count=20); finish_object(bpy.context.object, M['chrome'])

    def shoot(s, w, h, path, floor):
        if floor:
            bpy.ops.mesh.primitive_plane_add(size=200); bpy.context.object.is_shadow_catcher = True
        c = bpy.data.cameras.new('c'); c.type = 'ORTHO'; c.ortho_scale = max(w, h) * U; c.clip_end = 100
        o = bpy.data.objects.new('c', c); o.location = (0, 0, 50); s.collection.objects.link(o); s.camera = o
        r = s.render; r.engine = 'CYCLES'; r.resolution_x, r.resolution_y = w * SCALE, h * SCALE; r.film_transparent = True; r.filepath = path
        r.image_settings.file_format = 'PNG'; r.image_settings.color_mode = 'RGBA'
        s.cycles.samples = int(os.environ.get('GEAR_SAMPLES', '160')); s.cycles.use_denoising = True
        s.view_settings.view_transform = 'AgX'; s.view_settings.look = 'AgX - Medium High Contrast'; s.view_settings.exposure = -.15
        p = bpy.context.preferences.addons['cycles'].preferences
        for kind in ('OPTIX', 'CUDA', 'METAL', 'HIP'):
            try: p.compute_device_type = kind; p.get_devices()
            except Exception: continue
            if any(d.type == kind for d in p.devices):
                for d in p.devices: d.use = d.type == kind
                s.cycles.device = 'GPU'; break
        bpy.ops.render.render(write_still=True); print('DONE', os.path.basename(path), flush=True)

    size = KNOB_FRAME // SCALE
    for name in names:
        s = begin(); common(); path = os.path.join(folder, name + '.png')
        if name in KNOBS:
            t = Table(size * COLUMNS, size * (FRAMES // COLUMNS))
            for i in range(FRAMES): make_knob(name, t, size * (i % COLUMNS + .5), size * (i // COLUMNS + .5), math.radians(-SWEEP + 2 * SWEEP * i / (FRAMES - 1)))
            shoot(s, t.w, t.h, path, True)
        elif name == 'toggle':
            t = Table(160, 80)
            for i in (0, 1): make_toggle(t, 40 + 80 * i, 40, i == 1)
            shoot(s, 160, 80, path, True)
        else:
            g = GEAR[name]; {'pedal': make_pedal, 'amp': make_amp, 'cabinet': make_cabinet}[g['kind']](g); shoot(s, g['w'], g['h'], path, False)

# -------------------------------------------------------------------------------------------------------------- Outside it
def main():
    from PIL import Image
    def fade_edges(image):
        """Shadows of knobs end before their frame does, or it would show as a square on the case."""
        import numpy as np
        a = np.asarray(image).astype(float).copy(); n = KNOB_FRAME; at = (np.arange(n) + .5 - n / 2) / (n / 2); d = np.hypot(*np.meshgrid(at, at))
        m = np.clip((.95 - d) / (.95 - .69), 0, 1); m = m * m * (3 - 2 * m) # a knob has a radius of .67
        a[..., 3] *= np.tile(m, (a.shape[0] // n, a.shape[1] // n)); return Image.fromarray(a.round().astype('uint8'))

    everything = KNOBS + ['toggle'] + list(GEAR)
    names = [n for n in sys.argv[2:] if n in everything] or everything
    folder = os.environ.get('GEAR_RENDERS') or os.path.join(HERE, '..', '..', 'build', 'gear'); os.makedirs(folder, exist_ok=True)
    pack = sys.argv[1] == 'pack' # only from the renders that are there
    log = None if pack else subprocess.run([sys.argv[1], '-b', '--factory-startup', '-P', os.path.abspath(__file__), '--', folder, *names], capture_output=True, text=True, encoding='utf-8', errors='replace')
    for n in names:
        path = os.path.join(folder, n + '.png')
        if not pack and 'DONE ' + n + '.png' not in log.stdout: sys.exit(log.stdout[-3000:] + log.stderr[-3000:])
        image = Image.open(path).convert('RGBA')
        if n in KNOBS or n == 'toggle': image = fade_edges(image)
        image.save(os.path.join(HERE, n + '.webp'), quality=88, alpha_quality=95, method=6)
    keep = ('w', 'h', 'knobs', 'r', 'knob', 'toggles', 'lamp', 'switch', 'text', 'badge', 'grille', 'screen')
    pieces = {n: {**{k: g[k] for k in keep if k in g}, 'pedal': g['kind'] == 'pedal', 'write': {'button': 'f0f1ec', 'screen': 'ffc774'}.get(g.get('badge_kind'), '' if g['big'] else 'e6bd74' if g['kind'] == 'cabinet' else '0a0707'), 'ink': '%02x%02x%02x' % tuple(round(255 * (12.92 * c if c <= .0031308 else 1.055 * c ** (1 / 2.4) - .055)) for c in ((.003, .002, .002) if g['ink'] == DARK else g['ink']))} for n, g in GEAR.items()}
    with open(os.path.join(HERE, 'gear.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(dict(scale=SCALE, frames=FRAMES, columns=COLUMNS, frame=KNOB_FRAME, sweep=SWEEP, gear=pieces), f, indent=1)

if '--' in sys.argv: a = sys.argv[sys.argv.index('--') + 1:]; render(a[0], a[1:])
elif __name__ == '__main__': main()
