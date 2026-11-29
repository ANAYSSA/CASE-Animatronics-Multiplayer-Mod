"""Export attachment frames and skin weights using the same animated FBX as the mesh."""
import struct

from mathutils import Matrix, Vector


def unity_point(point, floor):
    return Vector((-point.x, point.z - floor, -point.y))


def vertex_masks(obj, source):
    masks = bytearray()
    for index in source:
        head = upper_l = upper_r = elbow_l = elbow_r = 0.0
        for group in obj.data.vertices[index].groups:
            bone = obj.vertex_groups[group.group].name.removeprefix("Bip01 ")
            weight = group.weight
            if bone in ("Neck", "Head"):
                head += weight
                continue
            side, _, joint = bone.partition(" ")
            below_elbow = joint in ("Forearm", "Hand") or joint.startswith("Finger")
            if joint == "UpperArm" or below_elbow:
                if side == "L":
                    upper_l += weight
                    elbow_l += weight if below_elbow else 0
                elif side == "R":
                    upper_r += weight
                    elbow_r += weight if below_elbow else 0
        for weight in (head, upper_l, upper_r, elbow_l, elbow_r):
            masks.append(round(255 * min(1.0, weight)))
    return masks


def socket_frame(rig, floor):
    def joint(name):
        bone = rig.pose.bones["Bip01 " + name]
        return unity_point(rig.matrix_world @ bone.head, floor)

    values = []
    for name in ("Neck", "L UpperArm", "R UpperArm", "L Forearm", "R Forearm"):
        values.extend(joint(name))
    for side in ("L", "R"):
        wrist = joint(side + " Hand")
        index = joint(side + " Finger1")
        middle = joint(side + " Finger2")
        little = joint(side + " Finger4")
        # The grip is in the palm, between the wrist and the knuckles. +Z
        # follows the fingers. Mirror the hand basis while preserving handedness.
        grip = wrist.lerp(middle, 0.68)
        forward = (middle - wrist).normalized()
        across = (index - little) if side == "R" else (little - index)
        up = forward.cross(across).normalized()
        right = up.cross(forward).normalized()
        basis = Matrix((right, up, forward)).transposed()
        if abs(basis.determinant() - 1) > 0.002:
            raise ValueError(f"Degenerate {side} hand basis on {rig.name}")
        rotation = basis.to_quaternion()
        values.extend((*grip, rotation.x, rotation.y, rotation.z, rotation.w))
    return struct.pack("<29f", *values)
