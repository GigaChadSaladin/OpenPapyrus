Scriptname Vanilla_ActorTest

Function RunSuite(OpenPapyrusTestSuite akSuite) Global
	akSuite.RunTest("Vanilla_Actor", "TEST_KilledActorIsDead", TEST_KilledActorIsDead())
EndFunction

; `Kill` only queues the kill, the actor dies later in the frame. In vanilla the next native runs a frame later, so `IsDead` is already true.
; A VM that runs both in the same frame still sees a living actor, and so does everything a script does to the body right after the kill
;
; No wait between `Kill` and `IsDead`, that is the test
Bool Function TEST_KilledActorIsDead() Global
	ActorBase wolf = Game.GetForm(0x00023ABE) as ActorBase ; EncWolf
	Int placed = 0
	Int dead = 0

	While placed < 5
		Actor target = Game.GetPlayer().PlaceActorAtMe(wolf)
		Utility.Wait(0.5)

		target.Kill()
		If target.IsDead()
			dead += 1
		EndIf
		target.Delete()
		placed += 1
	EndWhile

	Return dead == placed
EndFunction
