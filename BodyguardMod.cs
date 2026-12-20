using System;
using System.Collections.Generic;
using System.Windows.Forms;
using GTA;
using GTA.Math;
using GTA.Native;

namespace SmartBodyguardMod
{
    public class BodyguardMod : Script
    {
        private readonly List<Ped> _bodyguards = new List<Ped>();
        private const int MaxBodyguards = 4; // Limit for iOS performance
        private const int BodyguardMaxHealth = 10000; // Infinite health
        private bool _carRidingEnabled = true;

        public BodyguardMod()
        {
            Tick += OnTick;
            KeyDown += OnKeyDown;
        }

        private void OnTick(object sender, EventArgs e)
        {
            // Clean up dead or invalid bodyguards
            _bodyguards.RemoveAll(bg => !bg.Exists() || bg.IsDead);

            // Make bodyguards ride in the player's car if enabled
            if (_carRidingEnabled && Game.Player.Character.IsInVehicle())
            {
                Vehicle playerVehicle = Game.Player.Character.CurrentVehicle;
                foreach (Ped bodyguard in _bodyguards)
                {
                    if (bodyguard.Exists() && !bodyguard.IsInVehicle())
                    {
                        // Task bodyguard to get into the player's vehicle
                        Function.Call(Hash.TASK_ENTER_VEHICLE, bodyguard.Handle, playerVehicle.Handle, -1, -1, 1.0f, 1, 0);
                    }
                }
            }
        }

        private void OnKeyDown(object sender, KeyEventArgs e)
        {
            // Press F9 to spawn a bodyguard
            if (e.KeyCode == Keys.F9)
            {
                SpawnBodyguard();
            }
            // Press F10 to clear all bodyguards
            if (e.KeyCode == Keys.F10)
            {
                ClearBodyguards();
            }
        }

        private void SpawnBodyguard()
        {
            if (_bodyguards.Count >= MaxBodyguards)
            {
                GTA.UI.Notification.Show("~r~Max bodyguards reached!");
                return;
            }

            Ped player = Game.Player.Character;
            Vector3 spawnPos = player.Position + player.ForwardVector * 2.0f;

            // Spawn a bodyguard (using a standard model)
            Ped bodyguard = World.CreatePed(PedHash.ArmoredGuy, spawnPos);
            if (bodyguard == null) return;

            // Set bodyguard properties
            bodyguard.MaxHealth = BodyguardMaxHealth;
            bodyguard.Health = BodyguardMaxHealth;
            bodyguard.Armor = 500;
            bodyguard.IsPersistent = true;
            bodyguard.BlockPermanentEvents = true;
            bodyguard.RelationshipGroup = player.RelationshipGroup;

            // Give weapons
            bodyguard.Weapons.Give(WeaponHash.CarbineRifle, 9999, true, true);
            bodyguard.Weapons.Give(WeaponHash.Pistol, 9999, true, true);

            // Add to player's group (so he follows and attacks enemies)
            int groupIndex = Function.Call<int>(Hash.GET_PED_GROUP_INDEX, player.Handle);
            Function.Call(Hash.SET_PED_AS_GROUP_MEMBER, bodyguard.Handle, groupIndex);
            Function.Call(Hash.SET_PED_GROUP_MEMBER_VEHICLE, bodyguard.Handle, groupIndex, player.CurrentVehicle.Handle);

            // Make bodyguard follow and attack
            Function.Call(Hash.SET_PED_COMBAT_ATTRIBUTES, bodyguard.Handle, 46, true); // Always fight
            Function.Call(Hash.SET_PED_COMBAT_ATTRIBUTES, bodyguard.Handle, 5, true);  // Can fight armed
            Function.Call(Hash.SET_PED_FLEE_ATTRIBUTES, bodyguard.Handle, 0, false); // Never flee

            _bodyguards.Add(bodyguard);
            GTA.UI.Notification.Show("~g~Bodyguard spawned!");
        }

        private void ClearBodyguards()
        {
            foreach (Ped bodyguard in _bodyguards)
            {
                if (bodyguard.Exists())
                {
                    bodyguard.Delete();
                }
            }
            _bodyguards.Clear();
            GTA.UI.Notification.Show("~r~All bodyguards cleared.");
        }
    }
}
