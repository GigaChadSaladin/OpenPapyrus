Scriptname Vanilla_EquipTest

Function RunSuite(OpenPapyrusTestSuite akSuite) Global
	akSuite.RunTest("Vanilla_Equip", "TEST_UnequipThenEquip", TEST_UnequipThenEquip())
	akSuite.RunTest("Vanilla_Equip", "TEST_UnequipExThenEquipEx", TEST_UnequipExThenEquipEx())
EndFunction

; An item that is taken off and put back on right away has to be worn at the end
Bool Function TEST_UnequipThenEquip() Global
	Return IsWornAfterSwaps(False)
EndFunction

; Same with SKSE's versions. `EquipItemEx` does nothing while the item is still worn, and `UnequipItemEx` takes it off later
Bool Function TEST_UnequipExThenEquipEx() Global
	Return IsWornAfterSwaps(True)
EndFunction

; Uses a ring, so the player's weapons, spells and armor stay as they are
Bool Function IsWornAfterSwaps(Bool abUseSKSE) Global
	Actor player = Game.GetPlayer()
	Form ring = Game.GetForm(0x0003B97C) ; JewelryRingSilver
	Form previousRing = player.GetWornForm(0x00000040) ; Slot 36 - Ring

	player.AddItem(ring, 1, True)
	player.EquipItem(ring, False, True)
	Utility.Wait(0.5)

	; The pair does not fail every time, so repeat it
	Bool worn = player.IsEquipped(ring)
	Int round = 0
	While worn && round < 10
		Int swap = 0
		While swap < 10
			If abUseSKSE
				player.UnequipItemEx(ring)
				player.EquipItemEx(ring, 0, False, False)
			Else
				player.UnequipItem(ring, False, True)
				player.EquipItem(ring, False, True)
			EndIf
			swap += 1
		EndWhile
		Utility.Wait(0.2) ; Anything the game still has queued is applied by now
		worn = player.IsEquipped(ring)
		round += 1
	EndWhile

	player.UnequipItem(ring, False, True)
	player.RemoveItem(ring, 1, True)
	If previousRing
		Utility.Wait(0.2)
		player.EquipItem(previousRing, False, True)
	EndIf
	Return worn
EndFunction
