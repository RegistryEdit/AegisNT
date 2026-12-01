
_Use_decl_annotations_
NTSTATUS
DispatchCreateClose(
	_In_ PDEVICE_OBJECT DeviceObject,
	_Inout_ PIRP Irp
)
{
	UNREFERENCED_PARAMETER(DeviceObject);

	PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
	NTSTATUS Status = STATUS_SUCCESS;

	if (IrpSp->MajorFunction == IRP_MJ_CREATE)
	{
		Status = VerifyRequestorImageSignature(Irp);
		if (NT_SUCCESS(Status))
			IrpSp->FileObject->FsContext = MDV_AUTHORIZED_FILE_CONTEXT;
		else
			LogMessage("Denied device open from unapproved image (status 0x%08X).\n", Status);
	}
	else if (IrpSp->FileObject != NULL)
	{
		KernelDiagnostics::Close(IrpSp->FileObject);
		IrpSp->FileObject->FsContext = NULL;
	}

	Irp->IoStatus.Status = Status;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return Status;
}

static NTSTATUS IoctlKillProcess(PMDV_IOCTL_CONTEXT Ctx)
{
	PKILL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = ForceTerminateProcess(Input->ProcessId);
	Ctx->BytesReturned = sizeof(KILL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlAddProcessProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PPROCESS_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = AddProcessToProtectionList(Input->ProcessId);
	Ctx->BytesReturned = sizeof(PROCESS_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlRemoveProcessProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PPROCESS_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveProcessFromProtectionList(Input->ProcessId);
	Ctx->BytesReturned = sizeof(PROCESS_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlAddRegistryProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PREGISTRY_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->KeyPath[255] = L'\0';
	Status = AddRegistryPathToProtectionList(Input->KeyPath);
	Ctx->BytesReturned = sizeof(REGISTRY_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlRemoveRegistryProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PREGISTRY_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->KeyPath[255] = L'\0';
	Status = RemoveRegistryPathFromProtectionList(Input->KeyPath);
	Ctx->BytesReturned = sizeof(REGISTRY_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlAddFileProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PFILE_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->FilePath[259] = L'\0';
	Status = AddFilePathToProtectionList(Input->FilePath);
	Ctx->BytesReturned = sizeof(FILE_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlRemoveFileProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PFILE_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->FilePath[259] = L'\0';
	Status = RemoveFilePathFromProtectionList(Input->FilePath);
	Ctx->BytesReturned = sizeof(FILE_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlSetPpl(PMDV_IOCTL_CONTEXT Ctx)
{
	PPPL_CONTROL_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->RemoveProtection)
		Status = RemoveProcessPpl(Input->ProcessId);
	else
		Status = SetProcessPpl(Input->ProcessId, Input->ProtectionType, Input->ProtectionSigner, Input->Audit);
	Ctx->BytesReturned = sizeof(PPL_CONTROL_INPUT);
	return Status;
}

static NTSTATUS IoctlRemovePpl(PMDV_IOCTL_CONTEXT Ctx)
{
	PPPL_CONTROL_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveProcessPpl(Input->ProcessId);
	Ctx->BytesReturned = sizeof(PPL_CONTROL_INPUT);
	return Status;
}

static NTSTATUS IoctlClearAllProtection(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	ClearAllProtectionLists();
	return STATUS_SUCCESS;
}

static NTSTATUS IoctlRemoveAllObCallbacks(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return RemoveAllObCallbacks();
}

static NTSTATUS IoctlRemoveAllRegistryCallbacks(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return RemoveAllRegistryCallbacks();
}

static NTSTATUS IoctlRemoveAllFilters(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return RemoveAllFilters();
}

static NTSTATUS IoctlEnumCallbacks(PMDV_IOCTL_CONTEXT Ctx)
{
	return EnumerateAllCallbacks(Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlRemoveCallbackByAddress(PMDV_IOCTL_CONTEXT Ctx)
{
	PCALLBACK_REMOVE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveCallbackByAddress(Input->Type, Input->Address);
	Ctx->BytesReturned = sizeof(CALLBACK_REMOVE_INPUT);
	return Status;
}

static NTSTATUS IoctlQueryPpl(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(PPL_QUERY_INPUT)
		|| Ctx->OutputLength < sizeof(PPL_QUERY_OUTPUT))
		return STATUS_INVALID_PARAMETER;
	PPPL_QUERY_INPUT  Input  = static_cast<PPPL_QUERY_INPUT>(Ctx->InputBuffer);
	PPPL_QUERY_OUTPUT Output = static_cast<PPPL_QUERY_OUTPUT>(Ctx->OutputBuffer);
	NTSTATUS Status = QueryProcessPpl(Input->ProcessId, Output);
	Ctx->BytesReturned = sizeof(PPL_QUERY_OUTPUT);
	return Status;
}

static NTSTATUS IoctlSetCritical(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = SetProcessCritical(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlRemoveCritical(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveProcessCritical(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlHideProcess(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = HideProcess(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlUnhideProcess(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = UnhideProcess(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlHideProcessCid(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = HideProcessCid(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlQueryProcessAlive(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;

	PPROCESS_ALIVE_OUTPUT Output = NULL;
	Status = MdvGetOutput(Ctx, &Output);
	if (!NT_SUCCESS(Status)) return Status;

	RtlZeroMemory(Output, sizeof(*Output));
	Output->ProcessId = Input->ProcessId;
	Output->Alive = FALSE;

	BOOLEAN Alive = FALSE;
	QueryProcessAlive(Input->ProcessId, &Alive);
	Output->Alive = Alive;

	Ctx->BytesReturned = sizeof(PROCESS_ALIVE_OUTPUT);
	return STATUS_SUCCESS;
}

static NTSTATUS IoctlForceDeleteFile(PMDV_IOCTL_CONTEXT Ctx)
{
	PFORCE_DELETE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->FilePath[259] = L'\0';
	Status = ForceDeleteFile(Input->FilePath);
	Ctx->BytesReturned = sizeof(FORCE_DELETE_INPUT);
	return Status;
}

static NTSTATUS IoctlAdjustPrivileges(PMDV_IOCTL_CONTEXT Ctx)
{
	PPRIVILEGE_ADJUST_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = AdjustProcessPrivileges(Input->ProcessId, &Input->PrivilegeLuid, Input->Enable);
	Ctx->BytesReturned = sizeof(PRIVILEGE_ADJUST_INPUT);
	return Status;
}

static NTSTATUS IoctlQueueApc(PMDV_IOCTL_CONTEXT Ctx)
{
	PAPC_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = QueueProcessApc(Input->ProcessId, Input->ApcAction);
	Ctx->BytesReturned = sizeof(APC_INPUT);
	return Status;
}

static NTSTATUS IoctlEnumProcesses(PMDV_IOCTL_CONTEXT Ctx)
{
	return EnumerateProcesses(Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlProcessCreateBlock(PMDV_IOCTL_CONTEXT Ctx)
{
	PPROCESS_CREATE_BLOCK_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->Entry.ImagePattern[RTL_NUMBER_OF(Input->Entry.ImagePattern) - 1] = L'\0';
	Input->Entry.CommandPattern[RTL_NUMBER_OF(Input->Entry.CommandPattern) - 1] = L'\0';
	if (Input->Operation == PROCESS_CREATE_BLOCK_OP_ADD)
		Status = AddProcessCreateBlock(&Input->Entry);
	else if (Input->Operation == PROCESS_CREATE_BLOCK_OP_REMOVE)
		Status = RemoveProcessCreateBlock(&Input->Entry);
	else if (Input->Operation == PROCESS_CREATE_BLOCK_OP_CLEAR)
	{
		ClearProcessCreateBlocks();
		Status = STATUS_SUCCESS;
	}
	else
		Status = STATUS_INVALID_PARAMETER;
	Ctx->BytesReturned = sizeof(PROCESS_CREATE_BLOCK_INPUT);
	return Status;
}

static NTSTATUS IoctlEnumProcessCreateBlock(PMDV_IOCTL_CONTEXT Ctx)
{
	PVOID OutputBuffer = Ctx->OutputBuffer;
	if (Ctx->Irp->MdlAddress != NULL)
	{
		OutputBuffer = MmGetSystemAddressForMdlSafe(
			Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
		if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	}
	return EnumerateProcessCreateBlocks(OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlDriverImageBlock(PMDV_IOCTL_CONTEXT Ctx)
{
	PDRIVER_IMAGE_BLOCK_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->Entry.ImagePattern[RTL_NUMBER_OF(Input->Entry.ImagePattern) - 1] = L'\0';
	if (Input->Operation == DRIVER_IMAGE_BLOCK_OP_ADD)
		Status = AddDriverImageBlock(&Input->Entry);
	else if (Input->Operation == DRIVER_IMAGE_BLOCK_OP_REMOVE)
		Status = RemoveDriverImageBlock(&Input->Entry);
	else if (Input->Operation == DRIVER_IMAGE_BLOCK_OP_CLEAR)
	{
		ClearDriverImageBlocks();
		Status = STATUS_SUCCESS;
	}
	else
		Status = STATUS_INVALID_PARAMETER;
	Ctx->BytesReturned = sizeof(DRIVER_IMAGE_BLOCK_INPUT);
	return Status;
}

static NTSTATUS IoctlEnumDriverImageBlock(PMDV_IOCTL_CONTEXT Ctx)
{
	PVOID OutputBuffer = Ctx->OutputBuffer;
	if (Ctx->Irp->MdlAddress != NULL)
	{
		OutputBuffer = MmGetSystemAddressForMdlSafe(
			Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
		if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	}
	return EnumerateDriverImageBlocks(OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlDisableApc(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = DisableProcessApc(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlEnableApc(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = EnableProcessApc(Input->ProcessId);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlTerminateThread(PMDV_IOCTL_CONTEXT Ctx)
{
	PTERMINATE_THREAD_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->ProcessId == 0 || Input->ThreadId == 0) return STATUS_INVALID_PARAMETER;
	Status = ForceTerminateThread(Input->ThreadId, Input->ProcessId);
	Ctx->BytesReturned = sizeof(TERMINATE_THREAD_INPUT);
	return Status;
}

static NTSTATUS IoctlEnumThreadsAll(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_ENUM_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	return EnumerateThreadsAll(Input,
		static_cast<PTHREAD_ENUM_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlThreadSuspend(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_ID_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = SuspendThreadById(Input->ThreadId);
	Ctx->BytesReturned = sizeof(THREAD_ID_INPUT);
	return Status;
}

static NTSTATUS IoctlThreadResume(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_ID_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = ResumeThreadById(Input->ThreadId);
	Ctx->BytesReturned = sizeof(THREAD_ID_INPUT);
	return Status;
}

static NTSTATUS IoctlSetThreadPreviousMode(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_PREVIOUS_MODE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = SetThreadPreviousMode(Input->ThreadId, Input->PreviousMode);
	Ctx->BytesReturned = sizeof(THREAD_PREVIOUS_MODE_INPUT);
	return Status;
}

static NTSTATUS IoctlSetThreadApcQueueable(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_APC_QUEUEABLE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = SetThreadApcQueueable(Input->ThreadId, Input->Value);
	Ctx->BytesReturned = sizeof(THREAD_APC_QUEUEABLE_INPUT);
	return Status;
}

static NTSTATUS IoctlTerminateProcessMemory(PMDV_IOCTL_CONTEXT Ctx)
{
	PTERMINATE_PROCESS_MEMORY_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->ProcessId == 0) return STATUS_INVALID_PARAMETER;
	Status = WriteZeroMemoryToProcess(Input->ProcessId);
	Ctx->BytesReturned = sizeof(TERMINATE_PROCESS_MEMORY_INPUT);
	return Status;
}

static NTSTATUS IoctlTerminateProcessThreads(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(TERMINATE_PROCESS_THREADS_INPUT)
		|| Ctx->OutputLength < sizeof(TERMINATE_PROCESS_THREADS_OUTPUT))
		return STATUS_INVALID_PARAMETER;
	PTERMINATE_PROCESS_THREADS_INPUT Input =
		static_cast<PTERMINATE_PROCESS_THREADS_INPUT>(Ctx->InputBuffer);
	PTERMINATE_PROCESS_THREADS_OUTPUT Output =
		static_cast<PTERMINATE_PROCESS_THREADS_OUTPUT>(Ctx->OutputBuffer);
	NTSTATUS Status = ForceTerminateProcessThreads(Input->ProcessId, Output);
	if (!NT_SUCCESS(Status)) Output->LastStatus = Status;
	Ctx->BytesReturned = sizeof(TERMINATE_PROCESS_THREADS_OUTPUT);
	return Status;
}

static NTSTATUS IoctlStealToken(PMDV_IOCTL_CONTEXT Ctx)
{
	PSTEAL_TOKEN_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->SourceProcessId == 0 || Input->TargetProcessId == 0) return STATUS_INVALID_PARAMETER;
	Status = SetToken(Input->SourceProcessId, Input->TargetProcessId);
	Ctx->BytesReturned = sizeof(STEAL_TOKEN_INPUT);
	return Status;
}

static NTSTATUS IoctlLaunchAs(PMDV_IOCTL_CONTEXT Ctx)
{
	PLAUNCH_AS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->ImagePath[259] = L'\0';
	Input->ProcessId = 0;
	Input->ThreadId = 0;
	Input->ErrorCode = 0;
	Status = LaunchAs(Input->AccountType, Input->ImagePath, &Input->ProcessId, &Input->ThreadId);
	if (!NT_SUCCESS(Status)) Input->ErrorCode = Status;
	Ctx->BytesReturned = sizeof(LAUNCH_AS_INPUT);
	return Status;
}

static NTSTATUS IoctlVerify(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return STATUS_SUCCESS;
}

static NTSTATUS IoctlReadMemory(PMDV_IOCTL_CONTEXT Ctx)
{
	PMEMORY_READ_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Ctx->OutputLength <= sizeof(MEMORY_READ_INPUT)) return STATUS_BUFFER_TOO_SMALL;
	ULONG MaxRead = Ctx->OutputLength - sizeof(MEMORY_READ_INPUT);
	ULONG ReadSize = Input->Size;
	if (ReadSize > MaxRead) ReadSize = MaxRead;
	PVOID DataBuffer = reinterpret_cast<PUCHAR>(Ctx->InputBuffer) + sizeof(MEMORY_READ_INPUT);
	Status = ReadMemory(Input->ProcessId, Input->Address, ReadSize, DataBuffer);
	Ctx->BytesReturned = sizeof(MEMORY_READ_INPUT) + ReadSize;
	return Status;
}

static NTSTATUS IoctlWriteMemory(PMDV_IOCTL_CONTEXT Ctx)
{
	PMEMORY_WRITE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	ULONG WriteSize = Input->Size;
	if (WriteSize == 0)
	{
		Ctx->BytesReturned = sizeof(MEMORY_WRITE_INPUT);
		return STATUS_SUCCESS;
	}
	if (Ctx->InputLength < sizeof(MEMORY_WRITE_INPUT) + WriteSize) return STATUS_INVALID_PARAMETER;
	PVOID DataBuffer = reinterpret_cast<PUCHAR>(Ctx->InputBuffer) + sizeof(MEMORY_WRITE_INPUT);
	Status = WriteMemory(Input->ProcessId, Input->Address, WriteSize, DataBuffer);
	Ctx->BytesReturned = sizeof(MEMORY_WRITE_INPUT);
	return Status;
}

static NTSTATUS IoctlQuerySystemTables(PMDV_IOCTL_CONTEXT Ctx)
{
	return QuerySystemTables(
		static_cast<PSYSTEM_TABLES_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlEnumSystemTableEntries(PMDV_IOCTL_CONTEXT Ctx)
{
	const ULONG TableKind = (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(ULONG))
		? *static_cast<PULONG>(Ctx->InputBuffer) : MAXULONG;
	return EnumerateSystemTableEntries(TableKind,
		static_cast<PSYSTEM_TABLE_ENTRIES_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlEnumPidDbCache(PMDV_IOCTL_CONTEXT Ctx)
{
	return EnumeratePiDDBCache(
		static_cast<PPIDDB_CACHE_ENUM_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlEnumHalDispatch(PMDV_IOCTL_CONTEXT Ctx)
{
	const ULONG TableKind = (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(ULONG))
		? *static_cast<PULONG>(Ctx->InputBuffer) : MAXULONG;
	return EnumerateHalDispatchTable(TableKind,
		static_cast<PSYSTEM_TABLE_ENTRIES_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlEnumDpc(PMDV_IOCTL_CONTEXT Ctx)
{
	return EnumerateDpcQueue(
		static_cast<PDPC_ENUM_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlEnumHotkeys(PMDV_IOCTL_CONTEXT Ctx)
{
	if (KeGetCurrentIrql() != PASSIVE_LEVEL)
		return STATUS_INVALID_DEVICE_STATE;
	PEPROCESS Requestor = IoGetRequestorProcess(Ctx->Irp);
	if (Requestor == NULL)
		return STATUS_INVALID_PARAMETER;
	KAPC_STATE ApcState = {};
	const BOOLEAN Attach = Requestor != PsGetCurrentProcess();
	if (Attach) KeStackAttachProcess(Requestor, &ApcState);
	NTSTATUS Status = STATUS_UNSUCCESSFUL;
	__try {
		Status = EnumerateHotkeys(
			static_cast<PHOTKEY_ENUM_OUTPUT>(Ctx->OutputBuffer),
			Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
	} __finally {
		if (Attach) KeUnstackDetachProcess(&ApcState);
	}
	return Status;
}

static NTSTATUS IoctlRemoveHotkey(PMDV_IOCTL_CONTEXT Ctx)
{
	PHOTKEY_REMOVE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Ctx->OutputLength < 12) return STATUS_BUFFER_TOO_SMALL;
	// 禁止把其他线程附加到请求进程后调用 USER 内部函数。
	if (KeGetCurrentIrql() != PASSIVE_LEVEL || Ctx->Irp->RequestorMode != UserMode ||
		IoGetRequestorProcess(Ctx->Irp) != PsGetCurrentProcess() ||
		Ctx->Irp->Tail.Overlay.Thread != PsGetCurrentThread()) return STATUS_INVALID_DEVICE_STATE;
	const HOTKEY_REMOVE_INPUT Snapshot = *Input;
	HOTKEY_REMOVE_OUTPUT Output = {};
	Status = RemoveHotkey(&Snapshot, &Output.Detail, &Output.Diagnostic);
	Output.Size = Ctx->OutputLength >= sizeof(Output) ? sizeof(Output) : 12;
	Output.KernelStatus = Status;
	RtlCopyMemory(Ctx->OutputBuffer, &Output, Output.Size);
	Ctx->BytesReturned = Output.Size;
	return STATUS_SUCCESS; // 将原始 NTSTATUS 返回界面，区分不支持、快照过期和删除失败。
}

static NTSTATUS IoctlRemoveDpc(PMDV_IOCTL_CONTEXT Ctx)
{
	PDPC_REMOVE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveDpcEntry(Input);
	LogMessage("IoctlRemoveDpc: dpc=%p cpu=%u status=0x%08X\n",
		(PVOID)Input->DpcObject, Input->Cpu, (ULONG)Status);
	Ctx->BytesReturned = sizeof(DPC_REMOVE_INPUT);
	return Status;
}

static NTSTATUS IoctlRemovePidDbEntry(PMDV_IOCTL_CONTEXT Ctx)
{
	PPIDDB_REMOVE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemovePiDDBCacheEntry(Input);
	Ctx->BytesReturned = sizeof(PIDDB_REMOVE_INPUT);
	return Status;
}

static NTSTATUS IoctlEnumDrivers(PMDV_IOCTL_CONTEXT Ctx)
{
	return EnumerateDrivers(Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlLoadDriver(PMDV_IOCTL_CONTEXT Ctx)
{
	PDRIVER_CONTROL_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	return LoadDriverKernel(Input,
		static_cast<PDRIVER_CONTROL_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlUnloadDriver(PMDV_IOCTL_CONTEXT Ctx)
{
	PDRIVER_CONTROL_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	return UnloadDriverKernel(Input,
		static_cast<PDRIVER_CONTROL_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlHideDriver(PMDV_IOCTL_CONTEXT Ctx)
{
	PDRIVER_HIDE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	return HideDriverKernel(Input,
		static_cast<PDRIVER_HIDE_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlHideDriverCid(PMDV_IOCTL_CONTEXT Ctx)
{
	PDRIVER_HIDE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	return HideDriverKernelCid(Input,
		static_cast<PDRIVER_HIDE_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlSetPreviousMode(PMDV_IOCTL_CONTEXT Ctx)
{
	PCRITICAL_PROCESS_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = SetProcessPreviousMode(Input->ProcessId, Input->PreviousMode);
	Ctx->BytesReturned = sizeof(CRITICAL_PROCESS_INPUT);
	return Status;
}

static NTSTATUS IoctlInventory(PMDV_IOCTL_CONTEXT Ctx)
{
	PVOID OutputBuffer = Ctx->OutputBuffer;
	if (METHOD_FROM_CTL_CODE(Ctx->IoControlCode) == METHOD_OUT_DIRECT)
	{
		if (Ctx->Irp->MdlAddress == NULL) return STATUS_INVALID_PARAMETER;
		OutputBuffer = MmGetSystemAddressForMdlSafe(Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
		if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	}

	if (Ctx->IoControlCode == IOCTL_QUERY_ADVANCED)
	{
		if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(INVENTORY_QUERY_INPUT))
			return STATUS_INVALID_PARAMETER;
		if (OutputBuffer == NULL || Ctx->OutputLength < sizeof(INVENTORY_LIST_HEADER))
			return STATUS_BUFFER_TOO_SMALL;
		NTSTATUS Status = AdvancedQuery(static_cast<const INVENTORY_QUERY_INPUT*>(Ctx->InputBuffer),
			static_cast<PINVENTORY_LIST_OUTPUT>(OutputBuffer), Ctx->OutputLength);
		if (OutputBuffer != NULL && Ctx->OutputLength >= sizeof(INVENTORY_LIST_HEADER))
			Ctx->BytesReturned = static_cast<PINVENTORY_LIST_OUTPUT>(OutputBuffer)->Header.RequiredSize;
		return Status;
	}

	return InventoryDispatch(Ctx->IoControlCode, Ctx->InputBuffer, Ctx->InputLength,
		OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlRootkitScan(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->Irp->MdlAddress == NULL) return STATUS_INVALID_PARAMETER;
	PVOID OutputBuffer = MmGetSystemAddressForMdlSafe(
		Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
	if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	return RootkitScan(static_cast<const ROOTKIT_SCAN_INPUT*>(Ctx->InputBuffer),
		OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlAdvancedOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(ADVANCED_OPERATION_INPUT))
		return STATUS_INVALID_PARAMETER;
	if (Ctx->OutputLength < sizeof(ADVANCED_OPERATION_OUTPUT))
		return STATUS_BUFFER_TOO_SMALL;
	ADVANCED_OPERATION_INPUT Input = *static_cast<PADVANCED_OPERATION_INPUT>(Ctx->InputBuffer);
	NTSTATUS Status = AdvancedOperation(&Input,
		static_cast<PADVANCED_OPERATION_OUTPUT>(Ctx->InputBuffer));
	Ctx->BytesReturned = sizeof(ADVANCED_OPERATION_OUTPUT);
	return Status;
}

static NTSTATUS IoctlKernelReadMemory(PMDV_IOCTL_CONTEXT Ctx)
{
	PKERNEL_READ_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Ctx->OutputLength <= sizeof(KERNEL_READ_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	PKERNEL_READ_OUTPUT Output = static_cast<PKERNEL_READ_OUTPUT>(Ctx->OutputBuffer);
	ULONG MaxRead = Ctx->OutputLength - sizeof(KERNEL_READ_OUTPUT);
	ULONG ReadSize = Input->Size;
	if (ReadSize > MaxRead) ReadSize = MaxRead;
	PVOID DataBuffer = reinterpret_cast<PUCHAR>(Output) + sizeof(KERNEL_READ_OUTPUT);
	NTSTATUS ReadStatus = KrnlReadMemory(reinterpret_cast<PVOID>(Input->Address), DataBuffer, ReadSize);
	Output->BytesRead = NT_SUCCESS(ReadStatus) ? ReadSize : 0;
	Output->Status = ReadStatus;
	Ctx->BytesReturned = sizeof(KERNEL_READ_OUTPUT) + ReadSize;
	return ReadStatus;
}

static NTSTATUS IoctlKernelWriteMemory(PMDV_IOCTL_CONTEXT Ctx)
{
	PKERNEL_WRITE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	ULONG WriteSize = Input->Size;
	if (WriteSize == 0)
	{
		Ctx->BytesReturned = sizeof(KERNEL_WRITE_INPUT);
		return STATUS_SUCCESS;
	}
	if (Ctx->InputLength < sizeof(KERNEL_WRITE_INPUT) + WriteSize) return STATUS_INVALID_PARAMETER;
	PVOID DataBuffer = reinterpret_cast<PUCHAR>(Ctx->InputBuffer) + sizeof(KERNEL_WRITE_INPUT);
	Status = KrnlWriteMemory(reinterpret_cast<PVOID>(Input->Address), DataBuffer, WriteSize, Input->Method);
	Ctx->BytesReturned = sizeof(KERNEL_WRITE_INPUT);
	return Status;
}

static NTSTATUS IoctlDisableDse(PMDV_IOCTL_CONTEXT Ctx)
{
	NTSTATUS Status = KrnlDisableDse(static_cast<PDSE_CONTROL_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(DSE_CONTROL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlRestoreDse(PMDV_IOCTL_CONTEXT Ctx)
{
	NTSTATUS Status = KrnlRestoreDse(static_cast<PDSE_CONTROL_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(DSE_CONTROL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlQueryDse(PMDV_IOCTL_CONTEXT Ctx)
{
	NTSTATUS Status = KrnlQueryDse(static_cast<PDSE_CONTROL_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(DSE_CONTROL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlDllInjectApc(PMDV_IOCTL_CONTEXT Ctx)
{
	PDLL_INJECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->DllPath[259] = L'\0';
	Status = DllInjectApc(Input->ProcessId, Input->DllPath);
	Ctx->BytesReturned = sizeof(DLL_INJECT_INPUT);
	return Status;
}

static NTSTATUS IoctlDllInjectThread(PMDV_IOCTL_CONTEXT Ctx)
{
	PDLL_INJECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->DllPath[259] = L'\0';
	Status = DllInjectThread(Input->ProcessId, Input->DllPath);
	Ctx->BytesReturned = sizeof(DLL_INJECT_INPUT);
	return Status;
}

static NTSTATUS IoctlEnableDebug(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return KrnlEnableDebug();
}

static NTSTATUS IoctlDisableDebug(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return KrnlDisableDebug();
}

static NTSTATUS IoctlQueryDebugState(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(DEBUG_STATE_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	NTSTATUS Status = KrnlQueryDebug(static_cast<PDEBUG_STATE_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(DEBUG_STATE_OUTPUT);
	return Status;
}

static NTSTATUS IoctlEnumWindows(PMDV_IOCTL_CONTEXT Ctx)
{
	return EnumerateWindowsKernel(Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlWindowOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PWINDOW_OPERATION_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->NewTitle[255] = L'\0';
	Status = WindowOperation(Input);
	Ctx->BytesReturned = sizeof(WINDOW_OPERATION_INPUT);
	return Status;
}

static NTSTATUS IoctlGetCommandLine(PMDV_IOCTL_CONTEXT Ctx)
{
	PCOMMAND_LINE_INPUT CmdInput;
	NTSTATUS Status = MdvGetInput(Ctx, &CmdInput);
	if (!NT_SUCCESS(Status)) return Status;
	return GetCmdLine(CmdInput, Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlServiceOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PSERVICE_OPERATION_INPUT SvcInput;
	NTSTATUS Status = MdvGetInput(Ctx, &SvcInput);
	if (!NT_SUCCESS(Status)) return Status;
	SvcInput->ServiceName[127] = L'\0';
	return ServiceOperation(SvcInput, Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlRegOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PREG_OPERATION_INPUT RegInput;
	NTSTATUS Status = MdvGetInput(Ctx, &RegInput);
	if (!NT_SUCCESS(Status)) return Status;
	PVOID ExtraData = (PUCHAR)Ctx->InputBuffer + sizeof(REG_OPERATION_INPUT);
	ULONG ExtraSize = (Ctx->InputLength > sizeof(REG_OPERATION_INPUT)) ? (Ctx->InputLength - sizeof(REG_OPERATION_INPUT)) : 0;
	return RegOperation(RegInput, ExtraData, ExtraSize, Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlSessionOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PSESSION_OPERATION_INPUT SessInput;
	NTSTATUS Status = MdvGetInput(Ctx, &SessInput);
	if (!NT_SUCCESS(Status)) return Status;
	return SessionOperation(SessInput, Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlFirewallOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PFIREWALL_OPERATION_INPUT FwInput;
	NTSTATUS Status = MdvGetInput(Ctx, &FwInput);
	if (!NT_SUCCESS(Status)) return Status;
	return FirewallOperation(FwInput);
}

static NTSTATUS IoctlEnumFirewallRules(PMDV_IOCTL_CONTEXT Ctx)
{
	PVOID OutputBuffer = Ctx->OutputBuffer;
	if (Ctx->Irp->MdlAddress != NULL)
	{
		OutputBuffer = MmGetSystemAddressForMdlSafe(
			Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
		if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	}
	return EnumerateFirewallRulesKernel(OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlKernelPatternScan(PMDV_IOCTL_CONTEXT Ctx)
{
	PKERNEL_PATTERN_SCAN_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	PVOID OutputBuffer = Ctx->OutputBuffer;
	if (Ctx->Irp->MdlAddress != NULL)
	{
		OutputBuffer = MmGetSystemAddressForMdlSafe(
			Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
		if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	}
	return KernelPatternScan(Input, OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlSuspiciousMemoryScan(PMDV_IOCTL_CONTEXT Ctx)
{
	PSUSPECT_MEMORY_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	PVOID OutputBuffer = Ctx->OutputBuffer;
	if (Ctx->Irp->MdlAddress != NULL)
	{
		OutputBuffer = MmGetSystemAddressForMdlSafe(
			Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
		if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	}
	return SuspiciousMemoryScan(Input, OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlMemoryProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PMEMORY_PROTECT_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Ctx->OutputBuffer == NULL || Ctx->OutputLength < sizeof(MEMORY_PROTECT_OUTPUT))
		return STATUS_BUFFER_TOO_SMALL;
	Status = MemoryProtectRegion(Input, (PMEMORY_PROTECT_OUTPUT)Ctx->OutputBuffer);
	Ctx->BytesReturned = sizeof(MEMORY_PROTECT_OUTPUT);
	return Status;
}

static NTSTATUS IoctlMemoryAllocFree(PMDV_IOCTL_CONTEXT Ctx)
{
	PMEMORY_ALLOC_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Ctx->OutputBuffer == NULL || Ctx->OutputLength < sizeof(MEMORY_ALLOC_OUTPUT))
		return STATUS_BUFFER_TOO_SMALL;
	Status = MemoryAllocFreeRegion(Input, (PMEMORY_ALLOC_OUTPUT)Ctx->OutputBuffer);
	Ctx->BytesReturned = sizeof(MEMORY_ALLOC_OUTPUT);
	return Status;
}

static NTSTATUS IoctlMitigationQuery(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(ULONG)) return STATUS_INVALID_PARAMETER;
	ULONG MitPid = *(PULONG)Ctx->InputBuffer;
	return QueryMitigation(MitPid, Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlMitigationSet(PMDV_IOCTL_CONTEXT Ctx)
{
	PMITIGATION_SET_INPUT MitInput;
	NTSTATUS Status = MdvGetInput(Ctx, &MitInput);
	if (!NT_SUCCESS(Status)) return Status;
	Status = SetMitigation(MitInput);
	Ctx->BytesReturned = sizeof(MITIGATION_SET_INPUT);
	return Status;
}

static NTSTATUS IoctlEnumSyncObjects(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->Irp->MdlAddress == NULL) return STATUS_INVALID_PARAMETER;
	PVOID OutputBuffer = MmGetSystemAddressForMdlSafe(Ctx->Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
	if (OutputBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
	return EnumerateSyncObjects(OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlAddWindowProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PWINDOW_PROTECT_INPUT WinProt;
	NTSTATUS Status = MdvGetInput(Ctx, &WinProt);
	if (!NT_SUCCESS(Status)) return Status;
	Status = AddWindowProtect(WinProt);
	Ctx->BytesReturned = sizeof(WINDOW_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlRemoveWindowProtect(PMDV_IOCTL_CONTEXT Ctx)
{
	PWINDOW_PROTECT_INPUT WinProt;
	NTSTATUS Status = MdvGetInput(Ctx, &WinProt);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveWindowProtect(WinProt);
	Ctx->BytesReturned = sizeof(WINDOW_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlAddInjectionProtection(PMDV_IOCTL_CONTEXT Ctx)
{
	PINJECTION_PROTECT_INPUT InjProt;
	NTSTATUS Status = MdvGetInput(Ctx, &InjProt);
	if (!NT_SUCCESS(Status)) return Status;
	Status = AddInjectionProtect(InjProt);
	Ctx->BytesReturned = sizeof(INJECTION_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlRemoveInjectionProtection(PMDV_IOCTL_CONTEXT Ctx)
{
	PINJECTION_PROTECT_INPUT InjProt;
	NTSTATUS Status = MdvGetInput(Ctx, &InjProt);
	if (!NT_SUCCESS(Status)) return Status;
	Status = RemoveInjectionProtect(InjProt);
	Ctx->BytesReturned = sizeof(INJECTION_PROTECT_INPUT);
	return Status;
}

static NTSTATUS IoctlHandleClose(PMDV_IOCTL_CONTEXT Ctx)
{
	PHANDLE_CLOSE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->ProcessId == 0 || Input->HandleValue == 0) return STATUS_INVALID_PARAMETER;
	Status = ForceCloseHandle(Input->ProcessId, Input->HandleValue);
	Ctx->BytesReturned = sizeof(HANDLE_CLOSE_INPUT);
	return Status;
}

static NTSTATUS IoctlHandleDowngrade(PMDV_IOCTL_CONTEXT Ctx)
{
	PHANDLE_DOWNGRADE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->ProcessId == 0 || Input->HandleValue == 0) return STATUS_INVALID_PARAMETER;
	Input->NewHandleValue = 0;
	Status = DowngradeHandle(Input);
	Ctx->BytesReturned = sizeof(HANDLE_DOWNGRADE_INPUT);
	return Status;
}

static NTSTATUS IoctlHandleDupDowngrade(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(HANDLE_DUP_DOWNGRADE_INPUT)
		|| Ctx->OutputLength < sizeof(HANDLE_DUP_DOWNGRADE_OUTPUT))
		return STATUS_INVALID_PARAMETER;
	PHANDLE_DUP_DOWNGRADE_INPUT Input = static_cast<PHANDLE_DUP_DOWNGRADE_INPUT>(Ctx->InputBuffer);
	PHANDLE_DUP_DOWNGRADE_OUTPUT Output = static_cast<PHANDLE_DUP_DOWNGRADE_OUTPUT>(Ctx->OutputBuffer);
	if (Input->SourceProcessId == 0 || Input->SourceHandle == 0 || Input->TargetProcessId == 0)
		return STATUS_INVALID_PARAMETER;
	NTSTATUS Status = DuplicateAndDowngradeHandle(
		Input->SourceProcessId, Input->SourceHandle, Input->TargetProcessId, Input->NewAccess, Output);
	Ctx->BytesReturned = sizeof(HANDLE_DUP_DOWNGRADE_OUTPUT);
	return Status;
}

static NTSTATUS IoctlDisablePatchGuard(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(PG_CONTROL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	NTSTATUS Status = KrnlDisablePg(static_cast<PPG_CONTROL_OUTPUT>(Ctx->OutputBuffer), FALSE);
	Ctx->BytesReturned = sizeof(PG_CONTROL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlEnablePatchGuardInterception(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(PG_CONTROL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	NTSTATUS Status = KrnlEnablePgInterception(static_cast<PPG_CONTROL_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(PG_CONTROL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlClearPatchGuardKprcb(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(PG_CONTROL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	NTSTATUS Status = KrnlDisablePg(static_cast<PPG_CONTROL_OUTPUT>(Ctx->OutputBuffer), TRUE);
	Ctx->BytesReturned = sizeof(PG_CONTROL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlQueryPatchGuard(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(PG_CONTROL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	NTSTATUS Status = KrnlQueryPg(static_cast<PPG_CONTROL_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(PG_CONTROL_OUTPUT);
	return Status;
}

/* PPN 路径（第三路径）：PG 代码页 NX 化 + #PF 拦截。独立于主/辅路径。 */
static NTSTATUS IoctlEnablePpn(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(PG_CONTROL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	NTSTATUS Status = KrnlEnablePpn(static_cast<PPG_CONTROL_OUTPUT>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(PG_CONTROL_OUTPUT);
	return Status;
}
static NTSTATUS IoctlDisablePpn(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(PG_CONTROL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	PPG_CONTROL_OUTPUT Output = static_cast<PPG_CONTROL_OUTPUT>(Ctx->OutputBuffer);
	NTSTATUS Status = KrnlDisablePpn(Output);
	Ctx->BytesReturned = sizeof(PG_CONTROL_OUTPUT);
	return Status;
}

/* 取消 PatchGuard 相关 DPC：枚举全部 DPC 队列并解码，摘除 DeferredContext
   为非规范指针且 DeferredRoutine 落在 ntoskrnl 内的条目。
   输入可省略（缺省为 DryRun=0、MaxCancel=默认上限）。 */
static NTSTATUS IoctlCancelPatchGuardDpc(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(DPC_CANCEL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;

	PDPC_CANCEL_INPUT Input = NULL;
	if (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(DPC_CANCEL_INPUT))
		Input = static_cast<PDPC_CANCEL_INPUT>(Ctx->InputBuffer);

	PDPC_CANCEL_OUTPUT Output = static_cast<PDPC_CANCEL_OUTPUT>(Ctx->OutputBuffer);
	NTSTATUS Status = KrnlCancelPgDpcs(Input, Output);
	Ctx->BytesReturned = sizeof(DPC_CANCEL_OUTPUT);
	return Status;
}

/* 取消 PG 相关 APC：遍历所有内核线程的 KernelMode APC 队列，摘除
   KernelRoutine == ntoskrnl!KiDispatchCallout 且 RundownRoutine == NULL
   的条目。输入可省略（缺省 DryRun=0、MaxCancel=默认上限）。 */
static NTSTATUS IoctlCancelPatchGuardApc(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(APC_CANCEL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;

	PAPC_CANCEL_INPUT Input = NULL;
	if (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(APC_CANCEL_INPUT))
		Input = static_cast<PAPC_CANCEL_INPUT>(Ctx->InputBuffer);

	PAPC_CANCEL_OUTPUT Output = static_cast<PAPC_CANCEL_OUTPUT>(Ctx->OutputBuffer);
	NTSTATUS Status = KrnlCancelPgApcs(Input, Output);
	Ctx->BytesReturned = sizeof(APC_CANCEL_OUTPUT);
	return Status;
}

/* 列出所有内核 APC（只读清单，不摘链）。输入可省略，输出 APC_CANCEL_OUTPUT。 */
static NTSTATUS IoctlEnumerateApc(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(APC_CANCEL_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;

	PAPC_CANCEL_INPUT Input = NULL;
	if (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(APC_CANCEL_INPUT))
		Input = static_cast<PAPC_CANCEL_INPUT>(Ctx->InputBuffer);

	PAPC_CANCEL_OUTPUT Output = static_cast<PAPC_CANCEL_OUTPUT>(Ctx->OutputBuffer);
	NTSTATUS Status = KrnlListApcs(Input, Output);
	Ctx->BytesReturned = sizeof(APC_CANCEL_OUTPUT);
	return Status;
}

/* APC 投递捕获控制：Enable/Clear。输入可省略。 */
static NTSTATUS IoctlApcCaptureCtl(PMDV_IOCTL_CONTEXT Ctx)
{
	PAPC_CAPTURE_CTL_INPUT Input = NULL;
	if (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(APC_CAPTURE_CTL_INPUT))
		Input = static_cast<PAPC_CAPTURE_CTL_INPUT>(Ctx->InputBuffer);

	PAPC_CAPTURE_CTL_OUTPUT Output = NULL;
	if (Ctx->OutputBuffer != NULL && Ctx->OutputLength >= sizeof(APC_CAPTURE_CTL_OUTPUT))
		Output = static_cast<PAPC_CAPTURE_CTL_OUTPUT>(Ctx->OutputBuffer);

	NTSTATUS Status = KrnlApcCaptureCtl(Input, Output);
	Ctx->BytesReturned = sizeof(APC_CAPTURE_CTL_OUTPUT);
	return Status;
}

/* 读取 APC 捕获环形缓冲（变长，支持读并清空）。 */
static NTSTATUS IoctlApcCaptureRead(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(APC_CAPTURE_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;

	PAPC_CAPTURE_READ_INPUT Input = NULL;
	if (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(APC_CAPTURE_READ_INPUT))
		Input = static_cast<PAPC_CAPTURE_READ_INPUT>(Ctx->InputBuffer);

	return KrnlApcCaptureRead(Input,
		static_cast<PAPC_CAPTURE_OUTPUT>(Ctx->OutputBuffer),
		Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

/* 主动注入标记 APC。输入可省略。 */
static NTSTATUS IoctlInjectTestApc(PMDV_IOCTL_CONTEXT Ctx)
{
	PAPC_TEST_INPUT Input = NULL;
	if (Ctx->InputBuffer != NULL && Ctx->InputLength >= sizeof(APC_TEST_INPUT))
		Input = static_cast<PAPC_TEST_INPUT>(Ctx->InputBuffer);

	PAPC_TEST_OUTPUT Output = NULL;
	if (Ctx->OutputBuffer != NULL && Ctx->OutputLength >= sizeof(APC_TEST_OUTPUT))
		Output = static_cast<PAPC_TEST_OUTPUT>(Ctx->OutputBuffer);

	NTSTATUS Status = KrnlInjectTestApc(Input, Output);
	Ctx->BytesReturned = sizeof(APC_TEST_OUTPUT);
	return Status;
}

static NTSTATUS IoctlSetIdtLimit(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	ExecutePatchGuard();
	return STATUS_SUCCESS;
}

static NTSTATUS IoctlThreadHijackContext(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_HIJACK_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->ThreadId == 0 || Input->TargetRip == 0) return STATUS_INVALID_PARAMETER;
	Status = HijackThreadContext(Input->ThreadId, Input->TargetRip);
	Ctx->BytesReturned = sizeof(THREAD_HIJACK_INPUT);
	return Status;
}

static NTSTATUS IoctlThreadHijackTrapFrame(PMDV_IOCTL_CONTEXT Ctx)
{
	PTHREAD_HIJACK_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	if (Input->ThreadId == 0 || Input->TargetRip == 0) return STATUS_INVALID_PARAMETER;
	Status = HijackThreadTrapFrame(Input->ThreadId, Input->TargetRip);
	Ctx->BytesReturned = sizeof(THREAD_HIJACK_INPUT);
	return Status;
}

static NTSTATUS IoctlThreadRemoteCall(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(THREAD_REMOTE_CALL_INPUT)
		|| Ctx->OutputLength < sizeof(THREAD_REMOTE_CALL_OUTPUT))
		return STATUS_INVALID_PARAMETER;
	PTHREAD_REMOTE_CALL_INPUT  Input  = static_cast<PTHREAD_REMOTE_CALL_INPUT>(Ctx->InputBuffer);
	PTHREAD_REMOTE_CALL_OUTPUT Output = static_cast<PTHREAD_REMOTE_CALL_OUTPUT>(Ctx->OutputBuffer);
	if (Input->ThreadId == 0 || Input->Function == 0) return STATUS_INVALID_PARAMETER;
	NTSTATUS Status = RemoteCallInThread(Input->ThreadId, Input->Function,
		Input->Args[0], Input->Args[1], Input->Args[2], Input->Args[3], &Output->Result);
	Ctx->BytesReturned = sizeof(THREAD_REMOTE_CALL_OUTPUT);
	return Status;
}

static NTSTATUS IoctlThreadShellcodeInject(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(SHELLCODE_INJECT_INPUT)
		|| Ctx->OutputLength < sizeof(SHELLCODE_INJECT_OUTPUT))
		return STATUS_INVALID_PARAMETER;
	PSHELLCODE_INJECT_INPUT  Input  = static_cast<PSHELLCODE_INJECT_INPUT>(Ctx->InputBuffer);
	PSHELLCODE_INJECT_OUTPUT Output = static_cast<PSHELLCODE_INJECT_OUTPUT>(Ctx->OutputBuffer);
	if (Input->Id == 0 || Input->Size == 0) return STATUS_INVALID_PARAMETER;
	ULONG DataSize = Input->Size;
	if (Ctx->InputLength < sizeof(SHELLCODE_INJECT_INPUT) + DataSize) return STATUS_INVALID_PARAMETER;
	PUCHAR ShellcodeData = reinterpret_cast<PUCHAR>(Ctx->InputBuffer) + sizeof(SHELLCODE_INJECT_INPUT);
	ULONG_PTR AllocAddr = 0;
	NTSTATUS Status = InjectShellcode(Input->Id, ShellcodeData, DataSize, &AllocAddr);
	Output->AllocatedAddress = AllocAddr;
	Output->Status = Status;
	Ctx->BytesReturned = sizeof(SHELLCODE_INJECT_OUTPUT);
	return Status;
}

static NTSTATUS IoctlThreadInjectAndHijack(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(SHELLCODE_INJECT_INPUT)
		|| Ctx->OutputLength < sizeof(SHELLCODE_INJECT_OUTPUT))
		return STATUS_INVALID_PARAMETER;
	PSHELLCODE_INJECT_INPUT  Input  = static_cast<PSHELLCODE_INJECT_INPUT>(Ctx->InputBuffer);
	PSHELLCODE_INJECT_OUTPUT Output = static_cast<PSHELLCODE_INJECT_OUTPUT>(Ctx->OutputBuffer);
	if (Input->Id == 0 || Input->Size == 0) return STATUS_INVALID_PARAMETER;
	ULONG DataSize = Input->Size;
	if (Ctx->InputLength < sizeof(SHELLCODE_INJECT_INPUT) + DataSize) return STATUS_INVALID_PARAMETER;
	PUCHAR ShellcodeData = reinterpret_cast<PUCHAR>(Ctx->InputBuffer) + sizeof(SHELLCODE_INJECT_INPUT);
	ULONG_PTR AllocAddr = 0;
	NTSTATUS Status = InjectAndHijack(Input->Id, ShellcodeData, DataSize, &AllocAddr);
	Output->AllocatedAddress = AllocAddr;
	Output->Status = Status;
	Ctx->BytesReturned = sizeof(SHELLCODE_INJECT_OUTPUT);
	return Status;
}

static NTSTATUS IoctlHookQueryCapabilities(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(HOOK_CAPABILITIES_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
	PHOOK_CAPABILITIES_OUTPUT Output = static_cast<PHOOK_CAPABILITIES_OUTPUT>(Ctx->OutputBuffer);
	Output->Size = sizeof(HOOK_CAPABILITIES_OUTPUT);
	NTSTATUS Status = HookQueryCapabilities(Output);
	Output->LastStatus = Status;
	Ctx->BytesReturned = sizeof(HOOK_CAPABILITIES_OUTPUT);
	return Status;
}

static NTSTATUS IoctlHookEnum(PMDV_IOCTL_CONTEXT Ctx)
{
	return HookEnumerate(Ctx->OutputBuffer, Ctx->OutputLength, (PULONG)&Ctx->BytesReturned);
}

static NTSTATUS IoctlHookOperate(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->InputBuffer == NULL || Ctx->InputLength < sizeof(HOOK_REQUEST)
		|| Ctx->OutputLength < sizeof(HOOK_RECORD))
		return STATUS_INVALID_PARAMETER;
	PHOOK_REQUEST Input = static_cast<PHOOK_REQUEST>(Ctx->InputBuffer);
	PHOOK_RECORD Output = static_cast<PHOOK_RECORD>(Ctx->OutputBuffer);
	if (Input->Size == 0) Input->Size = sizeof(HOOK_REQUEST);
	if (Input->Operation == 0)
		Input->Operation = Ctx->IoControlCode == IOCTL_HOOK_INSTALL ? HOOK_OP_INSTALL :
			(Ctx->IoControlCode == IOCTL_HOOK_ENABLE ? HOOK_OP_ENABLE :
			 (Ctx->IoControlCode == IOCTL_HOOK_DISABLE ? HOOK_OP_DISABLE :
			  (Ctx->IoControlCode == IOCTL_HOOK_REMOVE ? HOOK_OP_REMOVE : HOOK_OP_VERIFY)));
	NTSTATUS Status = HookOperate(Input, Output);
	Output->Status = Status;
	Ctx->BytesReturned = sizeof(HOOK_RECORD);
	return Status;
}

static NTSTATUS IoctlHookRestoreAll(PMDV_IOCTL_CONTEXT Ctx)
{
	UNREFERENCED_PARAMETER(Ctx);
	return HookRestoreAll();
}

static NTSTATUS IoctlEtwProviderOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PETW_PROVIDER_OPERATION Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Status = EtwProvidersOperate(static_cast<const ETW_PROVIDER_OPERATION*>(Input));
	Ctx->BytesReturned = sizeof(ETW_PROVIDER_OPERATION);
	return Status;
}

static NTSTATUS IoctlEtwQueryProviders(PMDV_IOCTL_CONTEXT Ctx)
{
	if (Ctx->OutputLength < sizeof(ETW_PROVIDER_STATUS)) return STATUS_BUFFER_TOO_SMALL;
	EtwProvidersQuery(static_cast<PETW_PROVIDER_STATUS>(Ctx->OutputBuffer));
	Ctx->BytesReturned = sizeof(ETW_PROVIDER_STATUS);
	return STATUS_SUCCESS;
}

static NTSTATUS IoctlMsrOperation(PMDV_IOCTL_CONTEXT Ctx)
{
	PMSR_OPERATION_INPUT MsrInput;
	NTSTATUS Status = MdvGetInput(Ctx, &MsrInput);
	if (!NT_SUCCESS(Status)) return Status;
	if (MsrInput->Operation == MSR_OP_QUERY)
	{
		if (Ctx->OutputLength < sizeof(MSR_QUERY_OUTPUT)) return STATUS_BUFFER_TOO_SMALL;
		Status = MsrOperation(MsrInput, static_cast<PMSR_QUERY_OUTPUT>(Ctx->OutputBuffer));
		Ctx->BytesReturned = sizeof(MSR_QUERY_OUTPUT);
	}
	else
	{
		Status = MsrOperation(MsrInput, nullptr);
		Ctx->BytesReturned = sizeof(MSR_OPERATION_INPUT);
	}
	return Status;
}

static NTSTATUS IoctlProcessDisguise(PMDV_IOCTL_CONTEXT Ctx)
{
	PPROCESS_DISGUISE_INPUT Input;
	NTSTATUS Status = MdvGetInput(Ctx, &Input);
	if (!NT_SUCCESS(Status)) return Status;
	Input->Entry.FakeImagePath[RTL_NUMBER_OF(Input->Entry.FakeImagePath) - 1] = L'\0';
	if (Input->Entry.TargetPid == 0)
		return STATUS_INVALID_PARAMETER;
	if (Input->Entry.Mode == PROCESS_DISGUISE_MODE_CURRENT && Input->Entry.SourcePid == 0)
		return STATUS_INVALID_PARAMETER;
	Ctx->BytesReturned = sizeof(PROCESS_DISGUISE_INPUT);


	return ProcessDisguise(Input);
}

static const MDV_IOCTL_ENTRY G_IoctlTable[] = {
    { AegisDiagnostics::IoctlCapabilities, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlSetLayout, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlCaptureStack, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlCaptureVad, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlCaptureIpc, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlReadSnapshot, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlReleaseSnapshot, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlStartTrace, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlReadTrace, DiagnosticsDispatch },
    { AegisDiagnostics::IoctlStopTrace, DiagnosticsDispatch },
	/* ---- 进程操作：终止 / 保护 / PPL / 关键进程 / 隐藏 / 强制删除 / 权限 ---- */
	{ IOCTL_KILL_PROCESS,                    IoctlKillProcess },
	{ IOCTL_ADD_PROCESS_PROTECT,             IoctlAddProcessProtect },
	{ IOCTL_REMOVE_PROCESS_PROTECT,          IoctlRemoveProcessProtect },
	{ IOCTL_ADD_REGISTRY_PROTECT,            IoctlAddRegistryProtect },
	{ IOCTL_REMOVE_REGISTRY_PROTECT,         IoctlRemoveRegistryProtect },
	{ IOCTL_ADD_FILE_PROTECT,                IoctlAddFileProtect },
	{ IOCTL_REMOVE_FILE_PROTECT,             IoctlRemoveFileProtect },
	{ IOCTL_SET_PPL,                         IoctlSetPpl },
	{ IOCTL_REMOVE_PPL,                      IoctlRemovePpl },
	{ IOCTL_CLEAR_ALL_PROTECTION,            IoctlClearAllProtection },
	{ IOCTL_QUERY_PPL,                       IoctlQueryPpl },
	{ IOCTL_SET_CRITICAL,                    IoctlSetCritical },
	{ IOCTL_REMOVE_CRITICAL,                 IoctlRemoveCritical },
	{ IOCTL_HIDE_PROCESS,                    IoctlHideProcess },
	{ IOCTL_UNHIDE_PROCESS,                  IoctlUnhideProcess },
	{ IOCTL_HIDE_PROCESS_CID,                IoctlHideProcessCid },
	{ IOCTL_QUERY_PROCESS_ALIVE,             IoctlQueryProcessAlive },
	{ IOCTL_SET_PREVIOUS_MODE,               IoctlSetPreviousMode },
	{ IOCTL_FORCE_DELETE_FILE,               IoctlForceDeleteFile },
	{ IoctlFileCapabilities,               HandleFileCapabilities },
	{ IoctlFileInspect,                   HandleFileOperation },
	{ IoctlFileRemove,                  HandleFileOperation },
	{ IOCTL_ADJUST_PRIVILEGES,               IoctlAdjustPrivileges },
	{ IOCTL_QUEUE_APC,                       IoctlQueueApc },
	{ IOCTL_DISABLE_APC,                     IoctlDisableApc },
	{ IOCTL_ENABLE_APC,                      IoctlEnableApc },
	/* ---- 回调与过滤器 ---- */
	{ IOCTL_REMOVE_ALL_OBCALLBACKS,          IoctlRemoveAllObCallbacks },
	{ IOCTL_REMOVE_ALL_REGISTRYCALLBACKS,    IoctlRemoveAllRegistryCallbacks },
	{ IOCTL_REMOVE_ALL_FILTERS,              IoctlRemoveAllFilters },
	{ IOCTL_ENUM_CALLBACKS,                  IoctlEnumCallbacks },
	{ IOCTL_REMOVE_CALLBACK_BY_ADDRESS,      IoctlRemoveCallbackByAddress },
	/* ---- 进程枚举与创建拦截 ---- */
	{ IOCTL_ENUM_PROCESSES,                  IoctlEnumProcesses },
	{ IOCTL_ADD_PROCESS_CREATE_BLOCK,        IoctlProcessCreateBlock },
	{ IOCTL_REMOVE_PROCESS_CREATE_BLOCK,     IoctlProcessCreateBlock },
	{ IOCTL_ENUM_PROCESS_CREATE_BLOCK,       IoctlEnumProcessCreateBlock },
	{ IOCTL_DRIVER_IMAGE_BLOCK_OP,           IoctlDriverImageBlock },
	{ IOCTL_ENUM_DRIVER_IMAGE_BLOCK,         IoctlEnumDriverImageBlock },
	/* ---- 线程操作：枚举 / 挂起 / 恢复 / PreviousMode / ApcQueueable / 终止 ---- */
	{ IOCTL_TERMINATE_THREAD,                IoctlTerminateThread },
	{ IOCTL_ENUM_THREADS_ALL,                IoctlEnumThreadsAll },
	{ IOCTL_THREAD_SUSPEND,                  IoctlThreadSuspend },
	{ IOCTL_THREAD_RESUME,                   IoctlThreadResume },
	{ IOCTL_SET_THREAD_PREVIOUS_MODE,        IoctlSetThreadPreviousMode },
	{ IOCTL_SET_THREAD_APC_QUEUEABLE,        IoctlSetThreadApcQueueable },
	/* ---- 内存 / Token / 启动 ---- */
	{ IOCTL_TERMINATE_PROCESS_MEMORY,        IoctlTerminateProcessMemory },
	{ IOCTL_TERMINATE_PROCESS_THREADS,       IoctlTerminateProcessThreads },
	{ IOCTL_STEAL_TOKEN,                     IoctlStealToken },
	{ IOCTL_LAUNCH_AS,                       IoctlLaunchAs },
	{ IOCTL_VERIFY,                          IoctlVerify },
	{ IOCTL_READ_MEMORY,                     IoctlReadMemory },
	{ IOCTL_WRITE_MEMORY,                    IoctlWriteMemory },
	/* ---- 系统表查询：SSDT / Shadow / IDT / GDT / PiDDB / HalDispatch / DPC / 驱动 ---- */
	{ IOCTL_QUERY_SYSTEM_TABLES,             IoctlQuerySystemTables },
	{ IOCTL_ENUM_SYSTEM_TABLE_ENTRIES,       IoctlEnumSystemTableEntries },
	{ IOCTL_ENUM_PIDDB_CACHE,                IoctlEnumPidDbCache },
	{ IOCTL_ENUM_HAL_DISPATCH,               IoctlEnumHalDispatch },
	{ IOCTL_ENUM_DPC,                        IoctlEnumDpc },
	{ IOCTL_REMOVE_DPC,                      IoctlRemoveDpc },
	{ IOCTL_REMOVE_PIDDB_ENTRY,              IoctlRemovePidDbEntry },
	{ IOCTL_ENUM_HOTKEYS,                    IoctlEnumHotkeys },
	{ IOCTL_REMOVE_HOTKEY,                   IoctlRemoveHotkey },
	{ IOCTL_ENUM_DRIVERS,                    IoctlEnumDrivers },
	{ IOCTL_LOAD_DRIVER,                     IoctlLoadDriver },
	{ IOCTL_UNLOAD_DRIVER,                   IoctlUnloadDriver },
	{ IOCTL_HIDE_DRIVER,                     IoctlHideDriver },
	{ IOCTL_HIDE_DRIVER_CID,                 IoctlHideDriverCid },	/* ---- 库存查询（Inventory 家族，统一走 IoctlInventory） ---- */
	{ IOCTL_QUERY_CAPABILITIES,           IoctlInventory },
	{ IOCTL_QUERY_PROCESS,                IoctlInventory },
	{ IOCTL_QUERY_EPROCESS,               IoctlInventory },
	{ IOCTL_ENUM_THREADS,                 IoctlInventory },
	{ IOCTL_ENUM_HANDLES,                 IoctlInventory },
	{ IOCTL_ENUM_MODULES,                 IoctlInventory },
	{ IOCTL_ENUM_MEMORY,                  IoctlInventory },
	{ IOCTL_QUERY_MEMORY,                 IoctlInventory },
	{ IOCTL_ENUM_BIG_POOL,                IoctlInventory },
	{ IOCTL_ENUM_OBJECTS,                 IoctlInventory },
	{ IOCTL_ENUM_KERNEL_MODULES,          IoctlInventory },
	{ IOCTL_QUERY_DRIVER,                 IoctlInventory },
	{ IOCTL_ENUM_MINIFILTERS,             IoctlInventory },
	{ IOCTL_ENUM_WFP,                     IoctlInventory },
	{ IOCTL_ENUM_NDIS,                    IoctlInventory },
	{ IOCTL_QUERY_SECURITY,               IoctlInventory },
	{ IOCTL_QUERY_ADVANCED,               IoctlInventory },
	/* ---- 根工具包检测 / 高级操作 / 内核内存 ---- */
	{ IOCTL_ROOTKIT_SCAN,                    IoctlRootkitScan },
	{ IOCTL_ADVANCED_OPERATION,           IoctlAdvancedOperation },
	{ IOCTL_KERNEL_READ_MEMORY,              IoctlKernelReadMemory },
	{ IOCTL_KERNEL_WRITE_MEMORY,             IoctlKernelWriteMemory },
	{ IOCTL_MEMORY_PROTECT,                  IoctlMemoryProtect },
	{ IOCTL_MEMORY_ALLOC_FREE,               IoctlMemoryAllocFree },
	/* ---- DSE（驱动签名强制） ---- */
	{ IOCTL_DISABLE_DSE,                     IoctlDisableDse },
	{ IOCTL_RESTORE_DSE,                     IoctlRestoreDse },
	{ IOCTL_QUERY_DSE,                       IoctlQueryDse },
	/* ---- DLL 注入 / 调试 ---- */
	{ IOCTL_DLL_INJECT_APC,                  IoctlDllInjectApc },
	{ IOCTL_DLL_INJECT_THREAD,               IoctlDllInjectThread },
	{ IOCTL_ENABLE_DEBUG,                    IoctlEnableDebug },
	{ IOCTL_DISABLE_DEBUG,                   IoctlDisableDebug },
	{ IOCTL_QUERY_DEBUG_STATE,               IoctlQueryDebugState },
	/* ---- 窗口 / 命令行 / 服务 / 注册表 / 会话 ---- */
	{ IOCTL_ENUM_WINDOWS,                    IoctlEnumWindows },
	{ IOCTL_WINDOW_OPERATION,                IoctlWindowOperation },
	{ IOCTL_GET_COMMAND_LINE,                IoctlGetCommandLine },
	{ IOCTL_SERVICE_OPERATION,               IoctlServiceOperation },
	{ IOCTL_REG_OPERATION,                   IoctlRegOperation },
	{ IOCTL_SESSION_OPERATION,               IoctlSessionOperation },
	/* ---- 缓解 / 同步对象 / 防火墙 / 内存扫描 ---- */
	{ IOCTL_MITIGATION_QUERY,                IoctlMitigationQuery },
	{ IOCTL_MITIGATION_SET,                  IoctlMitigationSet },
	{ IOCTL_ENUM_SYNC_OBJECTS,               IoctlEnumSyncObjects },
	{ IOCTL_FIREWALL_OPERATION,              IoctlFirewallOperation },
	{ IOCTL_ENUM_FIREWALL_RULES,             IoctlEnumFirewallRules },
	{ IOCTL_KERNEL_PATTERN_SCAN,             IoctlKernelPatternScan },
	{ IOCTL_SUSPICIOUS_MEMORY_SCAN,          IoctlSuspiciousMemoryScan },
	/* ---- 窗口 / 注入保护 ---- */
	{ IOCTL_ADD_WINDOW_PROTECT,              IoctlAddWindowProtect },
	{ IOCTL_REMOVE_WINDOW_PROTECT,           IoctlRemoveWindowProtect },
	{ IOCTL_ADD_INJECTION_PROTECTION,        IoctlAddInjectionProtection },
	{ IOCTL_REMOVE_INJECTION_PROTECTION,     IoctlRemoveInjectionProtection },
	/* ---- 句柄操作 ---- */
	{ IOCTL_HANDLE_CLOSE,                    IoctlHandleClose },
	{ IOCTL_HANDLE_DOWNGRADE,                IoctlHandleDowngrade },
	{ IOCTL_HANDLE_DUP_DOWNGRADE,            IoctlHandleDupDowngrade },
	/* ---- PatchGuard / IDT 限制 ---- */
	{ IOCTL_DISABLE_PATCHGUARD,              IoctlDisablePatchGuard },
	{ IOCTL_ENABLE_PATCHGUARD_INTERCEPTION,  IoctlEnablePatchGuardInterception },
	{ IOCTL_CLEAR_PATCHGUARD_KPRCB,          IoctlClearPatchGuardKprcb },
	{ IOCTL_QUERY_PATCHGUARD,                IoctlQueryPatchGuard },
	{ IOCTL_ENABLE_PPN,                      IoctlEnablePpn },
	{ IOCTL_DISABLE_PPN,                     IoctlDisablePpn },
	{ IOCTL_CANCEL_PATCHGUARD_DPC,           IoctlCancelPatchGuardDpc },
	{ IOCTL_CANCEL_PATCHGUARD_APC,           IoctlCancelPatchGuardApc },
	{ IOCTL_ENUM_APC,                        IoctlEnumerateApc },
	{ IOCTL_APC_CAPTURE_CTL,                 IoctlApcCaptureCtl },
	{ IOCTL_APC_CAPTURE_READ,                IoctlApcCaptureRead },
	{ IOCTL_INJECT_TEST_APC,                 IoctlInjectTestApc },
	{ IOCTL_SET_IDT_LIMIT,                   IoctlSetIdtLimit },
	/* ---- 线程劫持 / 远程调用 / Shellcode ---- */
	{ IOCTL_THREAD_HIJACK_CONTEXT,           IoctlThreadHijackContext },
	{ IOCTL_THREAD_HIJACK_TRAPFRAME,         IoctlThreadHijackTrapFrame },
	{ IOCTL_THREAD_REMOTE_CALL,              IoctlThreadRemoteCall },
	{ IOCTL_THREAD_SHELLCODE_INJECT,         IoctlThreadShellcodeInject },
	{ IOCTL_THREAD_INJECT_AND_HIJACK,        IoctlThreadInjectAndHijack },
	/* ---- 系统调用挂钩 ---- */
	{ IOCTL_HOOK_QUERY_CAPABILITIES,         IoctlHookQueryCapabilities },
	{ IOCTL_HOOK_ENUM,                       IoctlHookEnum },
	{ IOCTL_HOOK_INSTALL,                    IoctlHookOperate },
	{ IOCTL_HOOK_ENABLE,                     IoctlHookOperate },
	{ IOCTL_HOOK_DISABLE,                    IoctlHookOperate },
	{ IOCTL_HOOK_REMOVE,                     IoctlHookOperate },
	{ IOCTL_HOOK_VERIFY,                     IoctlHookOperate },
	{ IOCTL_HOOK_RESTORE_ALL,                IoctlHookRestoreAll },
	/* ---- ETW / MSR / 进程伪装 ---- */
	{ IOCTL_ETW_PROVIDER_OPERATION,          IoctlEtwProviderOperation },
	{ IOCTL_ETW_QUERY_PROVIDERS,             IoctlEtwQueryProviders },
	{ IOCTL_MSR_OPERATION,                   IoctlMsrOperation },
	{ IOCTL_PROCESS_DISGUISE,                IoctlProcessDisguise },
	/* ---- VT-x / EPT ---- */
	{ IOCTL_VT_QUERY_STATUS,                 IoctlVtQueryStatus },
	{ IOCTL_VT_SELFTEST,                     IoctlVtSelfTest },
	{ IOCTL_VT_ENABLE,                       IoctlVtEnable },
	{ IOCTL_VT_DISABLE,                      IoctlVtDisable },
	{ IOCTL_VT_DIAGNOSTICS,                  IoctlVtDiagnostics },
};

_Use_decl_annotations_
NTSTATUS
DispatchDeviceControl(
	_In_ PDEVICE_OBJECT DeviceObject,
	_Inout_ PIRP Irp
)
{
	UNREFERENCED_PARAMETER(DeviceObject);

	NTSTATUS Status = STATUS_SUCCESS;
	ULONG BytesReturned = 0;
	PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);

	if (IrpSp->FileObject == NULL ||
		IrpSp->FileObject->FsContext != MDV_AUTHORIZED_FILE_CONTEXT)
	{
		Status = STATUS_ACCESS_DENIED;
		goto CompleteRequest;
	}

	{
		MDV_IOCTL_CONTEXT Ctx;
		RtlZeroMemory(&Ctx, sizeof(Ctx));
		Ctx.IoControlCode = IrpSp->Parameters.DeviceIoControl.IoControlCode;
		Ctx.InputBuffer   = Irp->AssociatedIrp.SystemBuffer;
		Ctx.InputLength   = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
		Ctx.OutputBuffer  = Irp->AssociatedIrp.SystemBuffer;
		Ctx.OutputLength  = IrpSp->Parameters.DeviceIoControl.OutputBufferLength;
		Ctx.DeviceObject  = DeviceObject;
		Ctx.Irp           = Irp;
		Ctx.IrpSp         = IrpSp;
		Ctx.BytesReturned = 0;

		// METHOD_OUT_DIRECT/METHOD_IN_DIRECT 的输出经 MDL 映射到用户缓冲区，
		// SystemBuffer 为 NULL。统一在此解析，避免各处理函数漏处理。
		if (METHOD_FROM_CTL_CODE(Ctx.IoControlCode) == METHOD_OUT_DIRECT ||
			METHOD_FROM_CTL_CODE(Ctx.IoControlCode) == METHOD_IN_DIRECT)
		{
			NTSTATUS ResolveStatus = MdvResolveOutputBuffer(&Ctx);
			if (!NT_SUCCESS(ResolveStatus))
			{
				Status = ResolveStatus;
				goto CompleteRequest;
			}
		}

		Status = MdvDispatchIoctl(&Ctx, G_IoctlTable, MDV_TABLE_COUNT(G_IoctlTable));
		BytesReturned = (ULONG)Ctx.BytesReturned;
	}

CompleteRequest:
	Irp->IoStatus.Status = Status;
	Irp->IoStatus.Information = BytesReturned;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return Status;
}

_Use_decl_annotations_
NTSTATUS
DispatchShutdown(
	_In_ PDEVICE_OBJECT DeviceObject,
	_Inout_ PIRP Irp
)
{
	UNREFERENCED_PARAMETER(DeviceObject);

	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}
