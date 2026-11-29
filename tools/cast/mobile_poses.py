"""Additional cooperative actions on the original Rocketbox bone hierarchy. Angles are in degrees."""
import math

import bpy
from mathutils import Quaternion, Vector


DURATIONS = {"Crouch": 1.5, "Interact": .75, "Fall": .85, "Rise": 1.15}


def smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def joint_angles(clip, t):
    bend = reach = lean = tip = 0.0
    if clip == "Crouch":
        bend = .86 + .025 * math.sin(2 * math.pi * t)
        lean = bend * 19
    elif clip == "Interact":
        reach = smooth(min(t / .38, (1 - t) / .47))
        lean = 14 * reach
    else:
        phase = t if clip == "Fall" else 1 - t
        tip = 84 * smooth((phase - .12) / .78)
        bend = smooth(phase / .44) * (.74 - .38 * smooth((phase - .43) / .52))
        lean = bend * 21
    result = {"Pelvis": (0, tip, 0), "Spine": (lean, 0, 0),
              "Spine1": (0, 0, -9 * reach), "Neck": (-.45 * lean, 0, 0)}
    for side in ("L", "R"):
        # Bend the knees over the feet, level the ankles, then extend one arm to interact.
        result[side + " Thigh"] = (-68 * bend, 0, 0)
        result[side + " Calf"] = (127 * bend, 0, 0)
        result[side + " Foot"] = (-59 * bend, 0, 0)
        arm = reach if side == "R" else .15 * reach
        result[side + " UpperArm"] = (-22 * bend - 61 * arm, 0, 0)
        result[side + " Forearm"] = (-17 * bend - 12 * arm, 0, 0)
    return result


class Poses:
    def __init__(self, rig):
        # Blender imports the rig's local joint bases from each model's FBX.
        # Convert common world axes into the neutral joint's basis before applying rotations.
        idle = next(a for a in bpy.data.actions if a.name.endswith("|Idle"))
        rig.animation_data.action = idle
        bpy.context.scene.frame_set(int(idle.frame_range[0]))
        self.rig = rig
        self.neutral = {b.name: b.matrix_basis.copy() for b in rig.pose.bones}
        self.axes = {}
        for b in rig.pose.bones:
            inv = (rig.matrix_world @ b.matrix).to_quaternion().inverted()
            self.axes[b.name] = [inv @ Vector(axis) for axis in ((1,0,0), (0,1,0), (0,0,1))]
        rig.animation_data.action = None
        for b in rig.pose.bones:
            b.matrix_basis = self.neutral[b.name]

    def sample(self, clip, phase):
        for joint, angles in joint_angles(clip, phase).items():
            name = "Bip01 " + joint
            b = self.rig.pose.bones[name]
            rotation = self.neutral[name].to_quaternion()
            for axis, degrees in zip(self.axes[name], angles):
                if degrees:
                    rotation = rotation @ Quaternion(axis, math.radians(degrees))
            b.rotation_mode = 'QUATERNION'
            b.rotation_quaternion = rotation
        bpy.context.view_layer.update()
