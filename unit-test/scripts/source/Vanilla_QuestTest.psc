Scriptname Vanilla_QuestTest

Function RunSuite(OpenPapyrusTestSuite akSuite) Global
	akSuite.RunTest("Vanilla_Quest", "TEST_StopClearsAliasesAtOnce", TEST_StopClearsAliasesAtOnce())
	akSuite.RunTest("Vanilla_Quest", "TEST_StopResetStartRefillsAliases", TEST_StopResetStartRefillsAliases())
EndFunction

; `Quest.Stop` flips the quest to stopped at once, but the game clears its aliases later in the frame. A script that reads the quest
; right after `Stop` runs a frame later in vanilla, so the aliases are already empty. A VM that runs the next native in the same frame
; reads them still filled (measured: all aliases still filled right after `Stop`, empty 0.5 s later). Scripts that stop a quest and then
; restart it ("Buy A Round" does this with its dialogue quest) depend on the aliases being gone before the next call
;
; No wait between `Stop` and the read, that is the test
Bool Function TEST_StopClearsAliasesAtOnce() Global
	Quest testQuest = GetTestQuest()

	If !StartRunning(testQuest)
		Return False
	EndIf

	testQuest.Stop()
	Return FilledAliases(testQuest) == 0
EndFunction

; `Stop`, `Reset`, `Start` back to back is how mods restart a quest. The quest must be running again, with its aliases filled again
Bool Function TEST_StopResetStartRefillsAliases() Global
	Quest testQuest = GetTestQuest()

	If !StartRunning(testQuest)
		Return False
	EndIf

	testQuest.Stop()
	testQuest.Reset()
	Bool started = testQuest.Start()
	Utility.Wait(0.05)

	Return started && testQuest.IsRunning() && FilledAliases(testQuest) > 0
EndFunction

; DarkBrotherhoodSanctuaryConversation1. A quest with no script and two aliases that are forced references, so a script can start it and
; the aliases fill by themselves
Quest Function GetTestQuest() Global
	Return Game.GetForm(0x0002E7B0) as Quest
EndFunction

; How many of the quest's aliases hold a reference. The ids are not known to start at 0 or 1, so ids 0 to 2 are read
Int Function FilledAliases(Quest akQuest) Global
	Int filled = 0
	Int aliasID = 0
	While aliasID <= 2
		ReferenceAlias refAlias = akQuest.GetAlias(aliasID) as ReferenceAlias
		If refAlias && refAlias.GetReference()
			filled += 1
		EndIf
		aliasID += 1
	EndWhile
	Return filled
EndFunction

; Quest running with its aliases filled. Waits between the calls so each one is finished before the next. False when the setup did not work
Bool Function StartRunning(Quest akQuest) Global
	If akQuest == None
		Return False
	EndIf

	akQuest.Stop()
	Utility.Wait(0.05)
	akQuest.Reset()
	Utility.Wait(0.05)
	akQuest.Start()
	Utility.Wait(0.05)

	Return akQuest.IsRunning() && FilledAliases(akQuest) > 0
EndFunction
