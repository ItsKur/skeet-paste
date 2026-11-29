"""Build the skeet 'kizaru' config from a neverlose config (decoded JSON) on top of
the user's current skeet config. Usage: kizaru.py nl.json base.cfg out.txt"""
import json, struct, sys, base64

MAGIC = bytes.fromhex('600dc0de')
BOOL, INT, BLOB = 1, 3, 12


def parse(stream, offset=12):
    records = []
    while offset + 8 <= len(stream):
        size, typ, pad, h = struct.unpack_from('<HBBI', stream, offset)
        records.append([h, typ, pad, bytearray(stream[offset + 8:offset + 8 + size])])
        offset += 8 + size
    return records


def build(header, records):
    out = bytearray(header)
    for h, typ, pad, value in records:
        out += struct.pack('<HBBI', len(value), typ, pad, h) + value
    return bytes(out)


def put(records, h, typ, value):
    raw = struct.pack('<B', int(bool(value))) if typ == BOOL else struct.pack('<i', int(value))
    for r in records:
        if r[0] == h and r[1] == typ:
            r[3] = bytearray(raw)
            return
    records.append([h, typ, 0, bytearray(raw)])


def get(records, h, default=None):
    for r in records:
        if r[0] == h:
            return r[3]
    return default


def djb2(s):
    x = 5381
    for c in s.encode():
        x = (x * 33 + c) & 0xffffffff
    return str(x)


nl = json.load(open(sys.argv[1]))[0]
base = open(sys.argv[2], 'rb').read()
start = base.find(MAGIC)
stream = base[start:]
header, records = stream[:12], parse(stream)

aimbot = nl[djb2('aimbot')]
rage = aimbot[djb2('ragebot')]['2090588523']
V = djb2('value')
POPUP = '4050482150'


def per_weapon(group, field, sub=None):
    rows = rage[djb2(group)]
    out = []
    for row in rows:
        node = row[djb2(field)] if not field.isdigit() else row[field]
        if sub:
            node = node[POPUP][djb2(sub) if not sub.isdigit() else sub]
        out.append(node[V])
    return out


hit_chance = per_weapon('ragebot_selection', 'ragebot_selection_hit_chance')
damage = per_weapon('ragebot_selection', 'ragebot_selection_minimum_damage')
hitboxes = per_weapon('ragebot_selection', 'ragebot_selection_hitboxes')
multipoint = per_weapon('ragebot_selection', 'ragebot_selection_multipoint')
head_scale = per_weapon('ragebot_selection', 'ragebot_selection_multipoint',
                        'ragebot_selection_multipoint_head_scale')
body_scale = per_weapon('ragebot_selection', 'ragebot_selection_multipoint',
                        'ragebot_selection_multipoint_body_scale')
auto_scope = per_weapon('ragebot_accuracy', 'ragebot_accuracy_auto_scope')
auto_stop = per_weapon('ragebot_accuracy', '2773962020')
auto_stop_options = per_weapon('ragebot_accuracy', '2773962020', '2237330625')
safe_points = per_weapon('ragebot_safety', 'ragebot_safety_safe_points')
body_aim = per_weapon('ragebot_safety', 'ragebot_safety_body_aim')
enabled_weapons = aimbot[djb2('ragebot')][djb2('weapons')]

# neverlose slot (inferred from the per-slot values) -> skeet group index.
# skeet: 0 Global 1 Pistol 2 SMG 3 Rifle 4 Shotgun 5 MG 6 Auto 7 AWP 8 SSG 9 Deagle 10 R8 11 Zeus
SLOT = {0: 0, 1: 1, 2: 5, 3: 4, 4: 6, 5: 7, 6: 2, 7: 8, 8: 9, 9: 12, 10: 13, 11: 15}
GROUP_BLOBS = [0x210D3A72, 0x9599E10A, 0xADB1D494, 0xBDCCCC63, 0x2BB92C57, 0x935CA480,
               0x2C3F27C1, 0x0D4168C1, 0x056F4E4F, 0x45F8FEC5, 0x85D3154A, 0x6B8A7FCE]
GROUP_ENABLED = [0xAA63A742, 0xFDB34D7A, 0x620DB85C, 0xDC62C451, 0x4841EBB5, 0x0C71A448,
                 0xD981AA17, 0xF6840D17, 0xE6E1718D, 0x0FD2E90B, 0x50B604BA, 0x9CF9D46E]
NL_HITBOX_BITS = [2, 4, 8, 0x30, 0xC0, 0x200]  # head chest stomach arms legs feet


def hitbox_mask(value):
    return sum(bit for i, bit in enumerate(NL_HITBOX_BITS) if value & (1 << i))


report = []
for group, slot in SLOT.items():
    put(records, GROUP_ENABLED[group], BOOL, group == 0 or enabled_weapons[slot])
    if group != 0 and not enabled_weapons[slot]:
        report.append(f'group {group}: neverlose slot {slot} disabled -> uses Global')
        continue
    blob = get(records, GROUP_BLOBS[group])
    sub_header = bytes(blob[:12]) if blob and blob[:4] == MAGIC else None
    if sub_header is None:
        sub_header = MAGIC + struct.pack('<II', 2, 0x92CA5DF1)
        sub = []
    else:
        sub = parse(bytes(blob))
    put(sub, 0x3F5E5553, INT, hit_chance[slot])
    put(sub, 0x18C0E6BE, INT, damage[slot])
    put(sub, 0x5B900854, INT, hitbox_mask(hitboxes[slot]) or 2)
    put(sub, 0xBFABB4A0, INT, hitbox_mask(multipoint[slot]))
    scales = [s for s in (head_scale[slot], body_scale[slot]) if s]
    put(sub, 0xA25029BA, INT, round(sum(scales) / len(scales)) if scales else 24)
    put(sub, 0x9E2B2E76, BOOL, auto_scope[slot])
    put(sub, 0xF5A00B3B, BOOL, safe_points[slot] >= 1)
    put(sub, 0x2B54548D, BOOL, body_aim[slot] >= 1)
    put(sub, 0xC06FD8CC, BOOL, auto_stop[slot])
    options = get(sub, 0x11195AD9)
    current = struct.unpack('<i', options)[0] if options else 0
    put(sub, 0x11195AD9, INT, (current & ~1) | (1 if auto_stop_options[slot] & 1 else 0))
    value = build(sub_header, sub)
    found = False
    for r in records:
        if r[0] == GROUP_BLOBS[group]:
            r[3] = bytearray(value)
            found = True
    if not found:
        records.append([GROUP_BLOBS[group], BLOB, 0, bytearray(value)])
    report.append(f'group {group}: hc {hit_chance[slot]} dmg {damage[slot]} hitboxes '
                  f'{hitbox_mask(hitboxes[slot]):#x} mp {hitbox_mask(multipoint[slot]):#x} '
                  f'scope {auto_scope[slot]} stop {auto_stop[slot]}')

# Fake lag (neverlose anti_aim_fake_lag), movement (main_movement), dormant aimbot.
anti_aim = aimbot[djb2('anti_aim')]
fake_lag = anti_aim[djb2('anti_aim_fake_lag')]
put(records, 0xF9BBEC7B, BOOL, fake_lag['3658569412'][V])
put(records, 0xF17FEF11, INT, min(15, fake_lag[djb2('anti_aim_fake_lag_limit')][V]))
put(records, 0xCA9768E6, INT, fake_lag[djb2('anti_aim_fake_lag_variability')][V])
movement = nl[djb2('miscellaneous')][djb2('main')][djb2('main_movement')]
put(records, 0xFE3FDAAB, BOOL, movement[djb2('main_movement_bunny_hop')][V])
put(records, 0xF2EB89E9, BOOL, movement[djb2('main_movement_air_strafe')][V])
put(records, 0xDB2172A1, BOOL, movement[djb2('main_movement_strafe_assist')][V])
put(records, 0x4CD278CA, BOOL, movement[djb2('main_movement_quick_stop')][V])
put(records, 0x5B1A5C7F, INT, 1 if movement[djb2('main_movement_air_duck')][V] else 0)
put(records, 0x9A030001, BOOL, True)  # dormant aimbot
put(records, 0x64715C40, BOOL, True)  # automatic penetration (penetrate walls on every slot)

out = build(header, records)
open(sys.argv[3], 'w').write(base64.b64encode(out).decode())
print('\n'.join(report))
print(len(out), 'bytes')
