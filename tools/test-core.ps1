param([switch]$Dataset)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$cmake=Join-Path $root '.local/cmake-3.28.6-windows-x86_64/bin/cmake.exe'
$prefix=Join-Path $root '.local/opencv-4.10.0-install'
$build=Join-Path $root 'build/core'
& $cmake -S (Join-Path $root 'src/core') -B $build -G 'Visual Studio 17 2022' -A x64 "-DOpenCV_DIR=$prefix" -DBUILD_TESTING=ON
if($LASTEXITCODE -ne 0){throw 'Core configure failed'}
& $cmake --build $build --config Release --parallel 4
if($LASTEXITCODE -ne 0){throw 'Core build failed'}
$dll=Get-ChildItem -LiteralPath $prefix -Recurse -Filter opencv_core4100.dll | Select-Object -First 1
if(-not $dll){throw 'OpenCV DLL missing'}
$savedPath=$env:PATH
try{
    $env:PATH=$dll.DirectoryName+[IO.Path]::PathSeparator+$savedPath
    & (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $build -C Release --output-on-failure
    if($LASTEXITCODE -ne 0){throw 'Core tests failed'}
    # Successful CTest logs are disposable; keep failed logs for diagnosis.
    $temporaryTests=[IO.Path]::GetFullPath((Join-Path $build 'Testing'))
    if(-not $temporaryTests.StartsWith([IO.Path]::GetFullPath($build)+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Unsafe test cleanup path'}
    if(Test-Path -LiteralPath $temporaryTests){Remove-Item -LiteralPath $temporaryTests -Recurse -Force}
    if($Dataset){
        foreach($group in @('normal','fisheye','supplementary')){
            $images=@(Get-ChildItem -LiteralPath (Join-Path $root "data/cvbook/$group") -File | Where-Object {$_.Extension -in '.jpg','.png'})
            if(-not $images.Count){throw "Dataset missing: $group"}
            foreach($image in $images){
                $result=& (Join-Path $build 'Release/calibration_detect_cli.exe') $image.FullName
                if($LASTEXITCODE -ne 0){throw "Detection failed: $($image.Name)"}
                if($result[0] -notmatch 'corners=54$'){throw 'Unexpected detection summary'}
            }
            Write-Output "$group : $($images.Count)/$($images.Count) PASS"
        }
    }
}finally{$env:PATH=$savedPath}
