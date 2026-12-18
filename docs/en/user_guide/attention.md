# Constraints and Precautions for MindStudio Ops Profiler

## Environment Constraints

- msOpProf depends on the `msopprof` executable file in the CANN package. The API usage in this file is the same as that in `msprof op`. This file is provided by the CANN package and does not need to be installed separately.
- To use the MindStudio Insight tool to view files output by msOpProf, you need to install the MindStudio Insight software package separately. For installation steps, see the [MindStudio Insight Installation Guide](https://gitcode.com/Ascend/msinsight/blob/26.3.0/docs/en/install_guide/mindstudio_insight_install_overview.md).

## Running Constraints

- After you press `Ctrl+C`, the operator execution stops, and the tool generates a profile data file based on existing information. If you do not need to generate the file, press `Ctrl+C` again.
- Do not initiate more than one profile data collection task on the same device.
- You are advised to collect profile data within 5 minutes and ensure that the set memory size is greater than 20 GB (for example, `docker run --memory=20g container_name`).
- Ensure that the profile data is stored in the current user directory that does not contain soft links. Otherwise, security issues may occur.

## Resource Constraints

To prevent memory exhaustion, the tool sets the following upper limits on input files and result data. When a limit is reached, the tool prints a message and terminates or skips the corresponding processing. These limits cannot currently be adjusted using parameters or environment variables.

- Configuration parsing: The JSON configuration file (for example, the file specified by `--custom-input`) must not exceed 10 MB. The `data_size` configuration item takes a value in the range (0, 30GB]. If the value is out of range, configuration validation fails.
- Input data files: A single input data file and a single tiling data file must not exceed 0.5 times the available system memory. If the system memory information cannot be read, the upper limit is 1 GB. If a file exceeds the limit, data collection terminates.
- Kernel and dump files: A single kernel binary file must not exceed 10 GB, and a dump file must not exceed 1 GB. If a file exceeds the limit, the tool reports that the file is too large and terminates or skips parsing of the corresponding file.
- Source files: A source file displayed in the code hotspot diagram must not exceed 10 MB. If a file exceeds the limit, its content is not written to the hotspot diagram, and other results are generated normally.
- MTE throughput diagram: The MTE throughput diagram of a single operator records at most 60 million time points (about 1 minute of operator running time, corresponding to about 4.3 GB of memory). Data beyond the limit is not displayed.

## File Permissions

- If you do not specify the `--output` parameter, the tool writes the results to the default file in the current working directory. To avoid permission issues, ensure that users in the group and other groups do not have the write permission on the parent directory of the current path.

## Security Precautions

- You need to ensure the execution security of executable files or applications.
  - You are advised to restrict the operation permission on executable files or applications to avoid privilege escalation risks.
  - Avoid high-risk operations (such as deleting files, deleting directories, changing passwords, and running privilege escalation commands) to prevent security risks.
- The tool loads shared libraries (`.so` files) from `LD_LIBRARY_PATH` while running. Before using the tool, ensure that the `LD_LIBRARY_PATH` environment variable is safe and trustworthy, the paths it points to do not involve soft links, and the permissions and owners of the paths meet security expectations and cannot be tampered with by third parties. Otherwise, arbitrary code injection may occur.

## General

- Before using `msopprof` or `msopprof simulator`, ensure that the application functions properly.
