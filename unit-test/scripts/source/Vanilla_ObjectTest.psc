Scriptname Vanilla_ObjectTest

Function RunSuite(OpenPapyrusTestSuite akSuite) Global
	akSuite.RunTest("Vanilla_Object", "TEST_PlacedObjectLoads3D", TEST_PlacedObjectLoads3D())
EndFunction

; `PlaceAtMe` returns the new reference at once, but its 3D is loaded later. In vanilla each check below runs a frame apart, so the 3D is there
; after a few of them. A VM that runs the checks in the same frame uses all of them up before the 3D can load
;
; No wait between `PlaceAtMe` and the checks, that is the test
Bool Function TEST_PlacedObjectLoads3D() Global
	Form dagger = Game.GetForm(0x0001397E) ; IronDagger
	Int placed = 0
	Int loaded = 0

	While placed < 10
		ObjectReference placedRef = Game.GetPlayer().PlaceAtMe(dagger)
		Int checks = 0
		While checks < 50 && !placedRef.Is3DLoaded()
			checks += 1
		EndWhile

		If checks < 50
			loaded += 1
		EndIf
		placedRef.Delete()
		placed += 1
	EndWhile

	Return loaded == placed
EndFunction
